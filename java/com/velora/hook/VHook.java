package com.velora.hook;

import android.content.ContentResolver;
import android.database.Cursor;
import android.location.Location;
import android.net.Uri;
import android.os.SystemClock;
import android.util.Log;
import java.lang.reflect.Method;

/**
 * Hook bodies, injected into system_server / GMS / Maps by the native module.
 *
 * LSPlant calls {@link #cb(Object[])} with args[0] = the receiver. {@code backup} is the
 * original method (set from native code after lsplant::Hook succeeds).
 */
public class VHook {
    public int id;
    public boolean isStatic;
    public Method backup;
    public static ContentResolver cr;
    public static native void resolveCr();

    private static final Uri URI = Uri.parse("content://com.velora.ridekit.coords/coord");
    private static final long CACHE_MS = 250;

    private static long lastRead = 0;
    private static boolean logged = false;
    private static boolean cbLogged = false;
    private static long lastMark = 0;
    private static boolean play = false;
    private static double lat = 0d, lon = 0d;
    private static float acc = 5f, speed = 0f, bearing = 0f;
    private static double alt = 15d;

    public Object cb(Object[] args) {
        try {
            if (!cbLogged) {
                cbLogged = true;
                Log.i("vhook", "cb first in " + android.os.Process.myPid() + " id=" + id
                        + " argc=" + (args == null ? -1 : args.length));
            }
            final int hookId = id;
            if (hookId >= 1 && hookId <= 18) refresh();
            switch (hookId) {
                case 1: // Location.getLatitude
                    if (play) return Double.valueOf(lat);
                    break;
                case 2: // Location.getLongitude
                    if (play) return Double.valueOf(lon);
                    break;
                case 3: // Location.isMock
                case 4: // Location.isFromMockProvider
                    return Boolean.FALSE;
                case 5: // Location.setMock
                    return null;
                case 6: // LocationManager.getLastKnownLocation
                    if (play) return makeLocation(args.length > 1 ? (String) args[1] : "gps");
                    break;
                case 7:
                case 8:
                case 9:
                case 10: // AppOpsManager.checkOp / checkOpNoThrow
                    if (args.length > 1 && "android:mock_location".equals(args[1])) {
                        return Integer.valueOf(0); // MODE_ALLOWED
                    }
                    break;
                case 11: // Settings.Secure.getString (static: args = [resolver, key])
                    int keyIdx = isStatic ? 1 : 2;
                    if (args.length > keyIdx && "mock_location".equals(args[keyIdx])) return null;
                    break;
                case 12:
                case 13: // LocationManager.requestLocationUpdates (2 overloads)
                    if (play) {
                        Object listener = args.length > 4 ? args[4] : null;
                        if (listener != null) {
                            onLocationChanged(listener, makeLocation("gps"));
                        }
                        return null;
                    }
                    break;
                case 14: // LocationManager.getCurrentLocation
                    if (play) {
                        Object consumer = args.length > 4 ? args[4] : null;
                        if (consumer != null) accept(consumer, makeLocation("gps"));
                        return null;
                    }
                    break;
                case 15: // LocationManager.getBestProvider
                    if (play) return "gps";
                    break;
                case 16:
                case 17: // FusedLocationProviderClient.getLastLocation / getCurrentLocation
                    if (play) {
                        Object task = forResult(makeLocation("fused"));
                        if (task != null) return task;
                    }
                    break;
                case 18: // FusedLocationProviderClient.requestLocationUpdates
                    if (play) {
                        Object callback = args.length > 2 ? args[2] : null;
                        if (callback != null) {
                            deliverLocationResult(callback, makeLocation("fused"));
                        }
                        return null;
                    }
                    break;
                default:
                    break;
            }
        } catch (Throwable t) {
            Log.w("vhook", "cb error id=" + id, t);
        }
        return callBackup(args);
    }

    private Object callBackup(Object[] args) {
        try {
            if (backup == null || args == null) return null;
            if (isStatic) {
                // static methods have no "this" in the LSPlant args array
                return backup.invoke(null, args);
            }
            if (args.length == 0) return null;
            int n = args.length - 1;
            Object[] rest = new Object[n];
            if (n > 0) System.arraycopy(args, 1, rest, 0, n);
            return backup.invoke(args[0], rest);
        } catch (Throwable t) {
            return defaultForPrimitive();
        }
    }

    /** LSPlant unboxes the returned Object for primitive return types - never hand it null. */
    private Object defaultForPrimitive() {
        switch (id) {
            case 1:
            case 2:
                return Double.valueOf(0d);
            case 3:
            case 4:
                return Boolean.FALSE;
            case 7:
            case 8:
            case 9:
            case 10:
                return Integer.valueOf(0);
            case 15:
                return "gps";
            default:
                return null;
        }
    }

    private static Location makeLocation(String provider) {
        Location l = new Location(provider == null ? "gps" : provider);
        l.setLatitude(lat);
        l.setLongitude(lon);
        l.setAccuracy(acc);
        l.setTime(System.currentTimeMillis());
        l.setElapsedRealtimeNanos(SystemClock.elapsedRealtimeNanos());
        l.setSpeed(speed);
        l.setBearing(bearing);
        l.setAltitude(alt);
        return l;
    }

    /** Tells the Velora app that the hook is alive (same call MainHook used to make). */
    public static void markActive() {
        try {
            ContentResolver r = cr;
            if (r == null) {
                resolveCr();
                r = cr;
            }
            if (r == null) return;
            r.call(URI, "set_hook_active", null, null);
            lastMark = SystemClock.elapsedRealtime();
        } catch (Throwable ignored) {
        }
    }


    private static void onLocationChanged(Object listener, Location loc) {
        try {
            Method m = listener.getClass().getMethod("onLocationChanged", Location.class);
            m.invoke(listener, loc);
        } catch (Throwable ignored) {
        }
    }

    private static void accept(Object consumer, Location loc) {
        try {
            Method m = consumer.getClass().getMethod("accept", Object.class);
            m.invoke(consumer, loc);
        } catch (Throwable ignored) {
        }
    }

    private static Object forResult(Location loc) {
        try {
            Class<?> tasks = Class.forName("com.google.android.gms.tasks.Tasks");
            Method m = tasks.getMethod("forResult", Object.class);
            return m.invoke(null, loc);
        } catch (Throwable t) {
            return null;
        }
    }

    private static void deliverLocationResult(Object callback, Location loc) {
        try {
            Class<?> lr = Class.forName("com.google.android.gms.location.LocationResult");
            Method create = lr.getMethod("create", java.util.List.class);
            Object result = create.invoke(null, java.util.Collections.singletonList(loc));
            Method onResult = callback.getClass().getMethod("onLocationResult", lr);
            onResult.invoke(callback, result);
        } catch (Throwable ignored) {
        }
    }

    private static void refresh() {
        long now = SystemClock.elapsedRealtime();
        if (now - lastMark > 60000L) markActive();
        if (now - lastRead < CACHE_MS) return;
        lastRead = now;
        try {
            ContentResolver r = cr;
            if (r == null) {
                resolveCr();
                r = cr;
            }
            if (r == null) return;
            Cursor c = r.query(URI, null, null, null, null);
            if (c == null) return;
            try {
                if (c.moveToFirst()) {
                    play = intCol(c, "play") == 1;
                    lat = dblCol(c, "lat", lat);
                    if (!logged) {
                        logged = true;
                        Log.i("vhook", "VHook active in " + android.os.Process.myPid()
                                + " play=" + play + " lat=" + lat + " lon=" + lon);
                    }
                    lon = dblCol(c, "lon", lon);
                    acc = (float) dblCol(c, "acc", acc);
                    speed = (float) dblCol(c, "speed", speed);
                    bearing = (float) dblCol(c, "bearing", bearing);
                    alt = dblCol(c, "alt", alt);
                } else {
                    play = false;
                }
            } finally {
                c.close();
            }
        } catch (Throwable t) {
            Log.w("vhook", "refresh error", t);
        }
    }

    private static int intCol(Cursor c, String name) {
        int i = c.getColumnIndex(name);
        if (i < 0) return 0;
        try {
            return c.getInt(i);
        } catch (Throwable t) {
            return 0;
        }
    }

    private static double dblCol(Cursor c, String name, double def) {
        int i = c.getColumnIndex(name);
        if (i < 0) return def;
        try {
            String s = c.getString(i);
            return s == null ? def : Double.parseDouble(s);
        } catch (Throwable t) {
            return def;
        }
    }
}

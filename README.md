# VeloraHook

Native Zygisk module (runs under **YukiZygisk**) that will hook the location APIs for
Velora Ride Kit — no Xposed / LSPosed / Vector needed.

## Status

- **v0.1.0 (stage 1)** — Zygisk entry + target filtering + logging.
  Proves YukiZygisk injects the module into `system_server` (`android`),
  `com.google.android.gms` and `com.google.android.apps.maps`.
- Stage 2 (next) — ART hooks (LSPlant): `Location.getLatitude/getLongitude`,
  `isMock` / `isFromMockProvider` / `setMock`, `LocationManager.getLastKnownLocation`,
  `AppOpsManager.checkOp*`, `Settings.Secure.getString("mock_location")`, then
  `FusedLocationProviderClient` + `requestLocationUpdates`.

## Install (test)

1. Build the zip (GitHub Actions → *Build VeloraHook* → artifact `VeloraHook-module`).
2. Manager → Modules → install zip → enable → **soft reboot**.
3. Check logs:

```sh
adb logcat -s vhook
# or on device: su -c 'logcat -d -s vhook | tail'
```

You should see `vhook: loaded`, `vhook: injected system_server`,
`vhook: injected com.google.android.gms`, `vhook: injected com.google.android.apps.maps`.

## Layout

```
module/module.prop   module metadata
jni/main.cpp         Zygisk module entry (pre/post App + Server specialize)
jni/zygisk.hpp       Zygisk API v5 header shipped with YukiZygisk
java/                Java hook bodies (stage 2, compiled to a dex embedded in the .so)
```

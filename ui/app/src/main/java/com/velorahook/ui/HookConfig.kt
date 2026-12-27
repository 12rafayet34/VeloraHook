package com.velorahook.ui

object HookConfig {
    const val DIR = "/data/.dusk/pmods/velorahook"
    const val FILE = "$DIR/config.conf"

    data class Model(
        var enabled: Boolean = true,
        var targets: MutableSet<String> = mutableSetOf(
            "android", "com.google.android.gms", "com.google.android.apps.maps",
        ),
    )

    val KNOWN = listOf(
        "android" to "System Framework (system_server)",
        "com.google.android.gms" to "Google Play Services",
        "com.google.android.apps.maps" to "Google Maps",
    )

    fun load(): Model {
        val text = Su.read(FILE)
        val m = Model(enabled = true, targets = mutableSetOf())
        text.split('\n').forEach { raw ->
            val line = raw.trim()
            if (line.isEmpty() || line.startsWith("#")) return@forEach
            val i = line.indexOf('=')
            if (i < 0) return@forEach
            val k = line.substring(0, i).trim()
            val v = line.substring(i + 1).trim()
            if (k == "enabled") m.enabled = v != "0"
            if (k == "target" && v.isNotEmpty()) m.targets.add(v)
        }
        if (m.targets.isEmpty()) {
            m.targets.addAll(listOf("android", "com.google.android.gms", "com.google.android.apps.maps"))
        }
        return m
    }

    fun save(m: Model): Boolean {
        val sb = StringBuilder()
        sb.append("# VeloraHook config — edited by the manager app\n")
        sb.append("enabled=").append(if (m.enabled) "1" else "0").append('\n')
        m.targets.forEach { sb.append("target=").append(it).append('\n') }
        return Su.write(FILE, sb.toString())
    }

    /** number of processes whose hook has been active (0 = not loaded / not started) */
    fun hookActiveCount(): Int =
        Su.run("logcat -d -s vhook 2>/dev/null | grep -c 'VHook active'").trim().toIntOrNull() ?: 0

    fun softReboot(): String = Su.run("/data/.dusk/.dusk soft-reboot 2>&1")
}

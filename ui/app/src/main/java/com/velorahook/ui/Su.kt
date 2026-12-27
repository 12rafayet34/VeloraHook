package com.velorahook.ui

object Su {
    fun run(cmd: String): String = try {
        val p = ProcessBuilder("su", "-c", cmd).redirectErrorStream(true).start()
        val out = p.inputStream.bufferedReader().readText()
        p.waitFor()
        out
    } catch (t: Throwable) {
        ""
    }

    fun read(path: String): String = run("cat '$path' 2>/dev/null")

    fun write(path: String, content: String): Boolean {
        val escaped = content.replace("'", "'\\''")
        return run("printf '%s' '$escaped' > '$path' && echo OK").contains("OK")
    }
}

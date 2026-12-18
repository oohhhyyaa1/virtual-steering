package com.virtualsteering

import java.net.HttpURLConnection
import java.net.URL

/**
 * Asks GitHub at most once a day whether a newer release exists. It reads only the version number; downloading is
 * up to the user. Can be turned off on the main menu.
 */
object Updates {
    const val REPO = "https://github.com/oohhhyyaa1/virtual-steering"
    const val RELEASE_PAGE = "$REPO/releases/latest"
    private const val DAY = 24 * 60 * 60 * 1000L

    /** "Later" hides the note until the app is started again. */
    @Volatile var later = false
    @Volatile private var checking = false

    /** The newer version's number, or null. */
    fun available(s: Settings): String? =
        s.latestVersion.takeIf { s.checkUpdates && !later && newer(it, V2.APP_VERSION) }

    /** Runs in the background; [onNew] is called there if a newer version turned up. */
    fun check(s: Settings, onNew: () -> Unit) {
        val age = System.currentTimeMillis() - s.updateCheckedAt
        if (!s.checkUpdates || checking || age in 0 until DAY) return
        checking = true
        Thread {
            try {
                val c = URL("https://api.github.com/repos/oohhhyyaa1/virtual-steering/releases/latest").openConnection() as HttpURLConnection
                c.connectTimeout = 6000; c.readTimeout = 8000
                c.setRequestProperty("User-Agent", "VirtualSteering")
                val tag = try {
                    if (c.responseCode == 200) org.json.JSONObject(c.inputStream.bufferedReader().use { it.readText() }).optString("tag_name") else ""
                } finally { c.disconnect() }
                if (parse(tag) != null) {
                    s.latestVersion = tag.removePrefix("v")
                    s.updateCheckedAt = System.currentTimeMillis()
                    if (available(s) != null) onNew()
                }
            } catch (_: Exception) {   // offline: next start tries again
            } finally { checking = false }
        }.apply { isDaemon = true; start() }
    }

    private fun parse(v: String): List<Int>? =
        v.removePrefix("v").split(".").map { it.toIntOrNull() ?: return null }.takeIf { it.size in 2..3 }

    fun newer(candidate: String, current: String): Boolean {
        val a = parse(candidate) ?: return false
        val b = parse(current) ?: return false
        for (i in 0 until 3) { val x = a.getOrElse(i) { 0 }; val y = b.getOrElse(i) { 0 }; if (x != y) return x > y }
        return false
    }
}

package com.virtualsteering

/**
 * Community preset library: the rules (no Android, tests: android/test/CommunityPresetsTest.kt).
 *
 * A catalogue (a small versioned JSON file in this project's repository) lists presets; each preset is the same JSON a local preset
 * uses. Everything downloaded is untrusted text: it is parsed as data only (never executed), size-limited, checked field by field
 * against a whitelist with numeric limits, and only then handed to the normal local preset store, where it becomes an ordinary preset
 * the user can edit or delete. Nothing is applied automatically: the user previews, installs, and applies it on purpose.
 * Downloads are allowed only from this project's own repository on raw.githubusercontent.com.
 */
object CommunityPresets {
    const val CATALOGUE_URL = "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/main/presets/catalogue.json"
    const val ALLOWED_HOST = "raw.githubusercontent.com"
    const val ALLOWED_PATH_PREFIX = "/oohhhyyaa1/virtual-steering/"
    const val MAX_CATALOGUE_BYTES = 256 * 1024
    const val MAX_PRESET_BYTES = 32 * 1024
    const val MAX_ENTRIES = 200

    class Entry(
        val id: String, val name: String, val game: String, val mode: Int, val description: String, val creator: String,
        val version: Int, val minAppVersion: String, val url: String, val verified: Boolean, val compatible: Boolean,
    )
    class Catalogue(val entries: List<Entry>, val rejected: List<String>, val error: String?)

    /** https, exactly our host and repository path, no credentials, no port, no traversal, ends in .json. */
    fun urlAllowed(url: String): Boolean {
        if (url.length > 300 || !url.startsWith("https://$ALLOWED_HOST/")) return false
        val path = url.substring("https://$ALLOWED_HOST".length)
        if (!path.startsWith(ALLOWED_PATH_PREFIX) || !path.endsWith(".json")) return false
        if (path.contains("..") || path.contains('\\') || path.contains('?') || path.contains('#') || path.contains('@') || path.contains("//")) return false
        return path.all { it.isLetterOrDigit() || it in "/_-.%" }
    }

    /** -1, 0, 1 comparing dotted numeric versions ("1.3.7" vs "1.10"); unparsable parts count as 0. */
    fun compareVersions(a: String, b: String): Int {
        val x = a.trim().removePrefix("v").split('.').map { it.toIntOrNull() ?: 0 }; val y = b.trim().removePrefix("v").split('.').map { it.toIntOrNull() ?: 0 }
        for (i in 0 until maxOf(x.size, y.size)) { val d = (x.getOrElse(i) { 0 }).compareTo(y.getOrElse(i) { 0 }); if (d != 0) return d }
        return 0
    }

    private fun modeOf(s: String?) = when (s) { "car" -> Protocol.MODE_CAR; "plane" -> Protocol.MODE_PLANE; "shooter" -> Protocol.MODE_SHOOTER; else -> null }
    private fun cleanId(s: String?) = s?.takeIf { it.length in 1..48 && it.all { c -> c.isLetterOrDigit() || c == '-' || c == '_' } }
    private fun text(s: Any?, max: Int): String? = (s as? String)?.takeIf { it.length <= max && it.none { c -> c.code < 32 && c != '\n' } }

    fun parseCatalogue(raw: String, appVersion: String): Catalogue {
        if (raw.length > MAX_CATALOGUE_BYTES) return Catalogue(emptyList(), emptyList(), "The catalogue is too large")
        val root = try { JsonLite.parse(raw) as? Map<*, *> } catch (_: JsonError) { null } ?: return Catalogue(emptyList(), emptyList(), "The catalogue is not valid")
        val ver = (root["schemaVersion"] as? Double)?.toInt()
        if (ver != 1) return Catalogue(emptyList(), emptyList(), if (ver == null) "The catalogue has no version" else "The catalogue is for a newer version of the app")
        val list = root["presets"] as? List<*> ?: return Catalogue(emptyList(), emptyList(), "The catalogue has no preset list")
        val out = ArrayList<Entry>(); val bad = ArrayList<String>(); val seen = HashSet<String>()
        for ((i, e) in list.withIndex()) {
            if (i >= MAX_ENTRIES) { bad += "more than $MAX_ENTRIES entries: the rest are ignored"; break }
            val o = e as? Map<*, *>; if (o == null) { bad += "entry ${i + 1}: not an object"; continue }
            val id = cleanId(o["id"] as? String); val name = text(o["name"], 60)?.trim()?.takeIf { it.isNotEmpty() }
            val mode = modeOf(o["mode"] as? String); val url = (o["url"] as? String)?.takeIf { urlAllowed(it) }
            val label = id ?: "entry ${i + 1}"
            if (id == null) { bad += "$label: bad id"; continue }
            if (!seen.add(id)) { bad += "$label: duplicate id"; continue }
            if (name == null) { bad += "$label: bad name"; continue }
            if (mode == null) { bad += "$label: mode must be car, plane or shooter"; continue }
            if (url == null) { bad += "$label: download address not allowed"; continue }
            val version = (o["version"] as? Double)?.takeIf { it >= 1 && it <= 100000 && it == Math.floor(it) }?.toInt()
            if (version == null) { bad += "$label: bad version"; continue }
            val minApp = (o["minAppVersion"] as? String)?.takeIf { it.length <= 16 && it.all { c -> c.isDigit() || c == '.' } } ?: "1.0"
            out += Entry(id, name, text(o["game"], 60) ?: "", mode, text(o["description"], 400) ?: "", text(o["creator"], 40) ?: "unknown", version, minApp, url,
                (o["verified"] as? Boolean) == true, compareVersions(appVersion, minApp) >= 0)
        }
        return Catalogue(out, bad, null)
    }

    class Checked(val json: String, val name: String, val mode: Int, val shownButtons: List<String>, val tips: String, val summary: String, val ignoredKeys: List<String>)
    class CheckResult(val ok: Checked?, val error: String?)

    private val knownKeys = setOf("schemaVersion", "id", "name", "subtitle", "mode", "tiltRange", "touchRange", "pitchRange", "deadzone", "expo", "curveType", "smoothing",
        "driftComp", "invertPitch", "rumbleStrength", "tips", "aimSens", "aimBoost", "wheelPrev", "wheelNext", "wheelPage", "buttons", "builtIn")

    /** Checks one downloaded preset file. Numbers outside the app's own limits are refused, not silently clamped. */
    fun checkPreset(raw: String, expectedMode: Int? = null): CheckResult {
        fun bad(why: String) = CheckResult(null, why)
        if (raw.length > MAX_PRESET_BYTES) return bad("The preset file is too large")
        val o = try { JsonLite.parse(raw) as? Map<*, *> } catch (_: JsonError) { null } ?: return bad("The preset file is not valid")
        if ((o["schemaVersion"] as? Double)?.toInt() != 1) return bad("The preset is for a different version of the app")
        fun num(k: String, lo: Double, hi: Double, d: Double): Double? {
            val v = o[k] ?: return d
            val x = (v as? Double)?.takeIf { it.isFinite() } ?: return null
            return if (x < lo || x > hi) null else x
        }
        fun int(k: String, lo: Int, hi: Int, d: Int): Int? { val x = num(k, lo.toDouble(), hi.toDouble(), d.toDouble()) ?: return null; return if (x == Math.floor(x)) x.toInt() else null }
        fun flag(k: String, d: Boolean): Boolean? { val v = o[k] ?: return d; return v as? Boolean }
        val name = text(o["name"], 60)?.trim()?.takeIf { it.isNotEmpty() } ?: return bad("Bad name")
        val subtitle = if (o["subtitle"] == null) "" else text(o["subtitle"], 80) ?: return bad("Bad subtitle")
        val tips = if (o["tips"] == null) "" else text(o["tips"], 800) ?: return bad("Bad notes (too long or has control characters)")
        val mode = int("mode", 0, 2, -1)?.takeIf { it >= 0 } ?: return bad("Bad mode")
        if (expectedMode != null && mode != expectedMode) return bad("The preset's mode does not match the catalogue")
        val tilt = num("tiltRange", 15.0, 180.0, 90.0) ?: return bad("tiltRange is out of range")
        val touch = num("touchRange", 90.0, 540.0, 270.0) ?: return bad("touchRange is out of range")
        val pitch = num("pitchRange", 10.0, 60.0, 30.0) ?: return bad("pitchRange is out of range")
        val dz = num("deadzone", 0.0, 0.2, 0.03) ?: return bad("deadzone is out of range")
        val expo = num("expo", 0.0, 1.0, 0.2) ?: return bad("expo is out of range")
        val curve = int("curveType", 0, 2, 0) ?: return bad("curveType is out of range")
        val smooth = num("smoothing", 0.0, 1.0, 0.35) ?: return bad("smoothing is out of range")
        val rumble = num("rumbleStrength", 0.2, 1.5, 1.0) ?: return bad("rumbleStrength is out of range")
        val aimSens = num("aimSens", 0.3, 4.0, 1.0) ?: return bad("aimSens is out of range")
        val aimBoost = num("aimBoost", 0.0, 0.3, 0.12) ?: return bad("aimBoost is out of range")
        val drift = flag("driftComp", true) ?: return bad("driftComp must be true or false")
        val inv = flag("invertPitch", false) ?: return bad("invertPitch must be true or false")
        fun bitOk(b: Int) = b == 0 || (b > 0 && b < (1 shl 18) && (b and (b - 1)) == 0)
        val wPrev = int("wheelPrev", 0, 262143, Protocol.D_LEFT)?.takeIf { bitOk(it) } ?: return bad("wheelPrev is not a controller button")
        val wNext = int("wheelNext", 0, 262143, Protocol.D_RIGHT)?.takeIf { bitOk(it) } ?: return bad("wheelNext is not a controller button")
        val wPage = int("wheelPage", 0, 262143, 0)?.takeIf { bitOk(it) } ?: return bad("wheelPage is not a controller button")

        val defs = Layouts.buttons(mode).associateBy { it.id }
        val arr = o["buttons"] as? List<*> ?: emptyList<Any>()
        if (arr.size > 40) return bad("Too many buttons")
        val buttons = ArrayList<Map<String, Any>>(); val ids = HashSet<String>(); val shown = ArrayList<String>()
        for ((i, e) in arr.withIndex()) {
            val b = e as? Map<*, *> ?: return bad("Button ${i + 1} is not an object")
            val id = b["id"] as? String ?: return bad("Button ${i + 1} has no id")
            if (id !in defs) return bad("Unknown button \"${id.take(24)}\" for this mode")
            if (!ids.add(id)) return bad("Button \"$id\" appears twice")
            val sh = (b["shown"] as? Boolean) ?: true
            val label = if (b["label"] == null) "" else text(b["label"], 24) ?: return bad("Button \"$id\" has a bad label")
            val bitD = if (b["bit"] == null) 0.0 else (b["bit"] as? Double) ?: return bad("Button \"$id\" has a bad bit")
            if (bitD != Math.floor(bitD) || bitD < 0 || bitD >= (1 shl 18) || !bitOk(bitD.toInt())) return bad("Button \"$id\" does not send a single controller button")
            buttons += mapOf("id" to id, "shown" to sh, "label" to label, "bit" to bitD.toInt())
            if (sh) shown += id
        }
        val ignored = o.keys.filterIsInstance<String>().filter { it !in knownKeys }.take(10)
        val clean = mapOf("schemaVersion" to 1, "id" to (cleanId(o["id"] as? String) ?: "community"), "name" to name, "subtitle" to subtitle, "mode" to mode,
            "tiltRange" to tilt, "touchRange" to touch, "pitchRange" to pitch, "deadzone" to dz, "expo" to expo, "curveType" to curve, "smoothing" to smooth,
            "driftComp" to drift, "invertPitch" to inv, "rumbleStrength" to rumble, "tips" to tips, "aimSens" to aimSens, "aimBoost" to aimBoost,
            "wheelPrev" to wPrev, "wheelNext" to wNext, "wheelPage" to wPage, "buttons" to buttons)       // builtIn is never copied: a download can not pose as a built-in preset
        val summary = when (mode) {
            Protocol.MODE_SHOOTER -> "Aim speed ${(aimSens * 100).toInt()}%, move dead zone ${(dz * 100).toInt()}%"
            Protocol.MODE_PLANE -> "Yoke +-${tilt.toInt()} degrees, pitch +-${pitch.toInt()} degrees, dead zone ${(dz * 100).toInt()}%"
            else -> "Tilt +-${tilt.toInt()} degrees, touch +-${touch.toInt()} degrees, dead zone ${(dz * 100).toInt()}%"
        }
        return CheckResult(Checked(JsonLite.write(clean), name, mode, shown, tips, summary, ignored), null)
    }
}

/** Which community presets are installed here, and as which local preset (so they can be updated or removed). Corrupt data = nothing installed. */
class CommunityInstalled(raw: String?) {
    class Item(val localId: String, val version: Int)
    private val map = LinkedHashMap<String, Item>()
    init {
        val m = try { JsonLite.parse(raw ?: "") as? Map<*, *> } catch (_: JsonError) { null }
        (m?.get("installed") as? Map<*, *>)?.forEach { (k, v) ->
            val id = k as? String; val o = v as? Map<*, *>
            val local = (o?.get("local") as? String)?.takeIf { it.length in 1..64 }; val ver = (o?.get("version") as? Double)?.toInt()
            if (id != null && local != null && ver != null && map.size < 500) map[id] = Item(local, ver)
        }
    }
    fun get(id: String) = map[id]
    fun put(id: String, localId: String, version: Int) { map[id] = Item(localId, version) }
    fun remove(id: String) { map.remove(id) }
    fun toJson(): String = JsonLite.write(mapOf("installed" to map.entries.associate { it.key to mapOf("local" to it.value.localId, "version" to it.value.version) }))
}

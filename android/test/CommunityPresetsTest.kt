// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\{JsonLite,Protocol,Layouts,CommunityPresets}.kt android\test\CommunityPresetsTest.kt -include-runtime -nowarn -d x.jar
import com.virtualsteering.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
const val OK_URL = "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/main/presets/community/gta5.json"
fun entry(id: String = "gta5", url: String = OK_URL, extra: String = "") =
    """{"id":"$id","name":"GTA 5 driving","game":"Grand Theft Auto V","mode":"car","description":"d","creator":"someone","version":2,"minAppVersion":"1.3.7","url":"$url"$extra}"""
fun cat(vararg e: String) = """{"schemaVersion":1,"presets":[${e.joinToString(",")}]}"""
fun preset(extra: String = "", buttons: String = """[{"id":"horn","shown":true,"label":"HONK","bit":4096},{"id":"lights","shown":false,"label":"","bit":256}]""") =
    """{"schemaVersion":1,"id":"x","name":"My GTA","mode":0,"tiltRange":120,"touchRange":300,"deadzone":0.05,"tips":"Set steering to 100%","buttons":$buttons$extra}"""

fun main() {
    // ---- download addresses: only this project's own repository over https ----
    check(CommunityPresets.urlAllowed(OK_URL), "the project's own raw URL")
    for (u in listOf("http://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/main/a.json", "https://evil.example/oohhhyyaa1/virtual-steering/a.json",
        "https://raw.githubusercontent.com/other/repo/main/a.json", "https://raw.githubusercontent.com.evil.com/oohhhyyaa1/virtual-steering/a.json",
        "https://raw.githubusercontent.com@evil.com/oohhhyyaa1/virtual-steering/a.json", "https://raw.githubusercontent.com:444/oohhhyyaa1/virtual-steering/a.json",
        "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/../../x/a.json", "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/a.json?x=1",
        "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/a.exe", "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering//a.json",
        "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/a b.json", "file:///etc/passwd", "", "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/" + "a".repeat(400) + ".json"))
        check(!CommunityPresets.urlAllowed(u), "refused: ${u.take(70)}")

    // ---- versions ----
    check(CommunityPresets.compareVersions("1.3.7", "1.3.7") == 0 && CommunityPresets.compareVersions("1.10", "1.9") > 0 && CommunityPresets.compareVersions("1.3", "1.3.1") < 0 && CommunityPresets.compareVersions("v2", "1.9.9") > 0, "version order")

    // ---- catalogue ----
    run {
        val c = CommunityPresets.parseCatalogue(cat(entry(), entry("b", extra = ""), """{"id":"c","name":"x","mode":"plane","version":1,"url":"$OK_URL","verified":true}"""), "1.3.7")
        check(c.error == null && c.entries.size == 3 && c.rejected.isEmpty(), "valid catalogue: ${c.rejected} ${c.error}")
        check(c.entries[0].mode == Protocol.MODE_CAR && c.entries[0].version == 2 && c.entries[0].compatible && !c.entries[0].verified && c.entries[2].verified && c.entries[2].mode == Protocol.MODE_PLANE, "fields")
        check(CommunityPresets.parseCatalogue(cat(entry()), "1.3.6").entries[0].compatible.not(), "needs a newer app: flagged, still listed")
        check(CommunityPresets.parseCatalogue(cat(), "1.3.7").let { it.error == null && it.entries.isEmpty() }, "an empty catalogue is fine")
        val mixed = CommunityPresets.parseCatalogue(cat(entry(), entry(), entry("d", url = "https://evil.example/x.json"), """{"id":"e","name":"x","mode":"boat","version":1,"url":"$OK_URL"}""",
            """{"id":"../f","name":"x","mode":"car","version":1,"url":"$OK_URL"}""", """{"id":"g","name":"x","mode":"car","version":0,"url":"$OK_URL"}""", "5"), "1.3.7")
        check(mixed.entries.size == 1 && mixed.rejected.size == 6, "bad entries rejected one by one, good ones kept: ${mixed.rejected}")
        check(mixed.rejected.any { it.contains("duplicate") } && mixed.rejected.any { it.contains("address") } && mixed.rejected.any { it.contains("mode") }, "reasons are given")
        for (b in listOf("", "{", "[]", "null", """{"schemaVersion":2,"presets":[]}""", """{"schemaVersion":1}""", """{"presets":[]}""", "x".repeat(CommunityPresets.MAX_CATALOGUE_BYTES + 1)))
            check(CommunityPresets.parseCatalogue(b, "1.3.7").error != null, "garbage catalogue refused: ${b.take(20)}")
        val many = cat(*Array(250) { entry("p$it") }); check(CommunityPresets.parseCatalogue(many, "1.3.7").entries.size == CommunityPresets.MAX_ENTRIES, "bounded")
    }

    // ---- preset files ----
    run {
        val r = CommunityPresets.checkPreset(preset(), Protocol.MODE_CAR)
        check(r.ok != null, "valid preset: ${r.error}")
        val c = r.ok!!
        check(c.name == "My GTA" && c.mode == 0 && c.shownButtons == listOf("horn") && c.tips == "Set steering to 100%" && c.summary.contains("120"), "contents")
        // the normalized JSON is what gets imported: parse it again and check key fields
        val back = JsonLite.parse(c.json) as Map<*, *>
        check(back["tiltRange"] == 120.0 && (back["buttons"] as List<*>).size == 2 && back["id"] == "x", "normalized")
        check(CommunityPresets.checkPreset(preset(), Protocol.MODE_SHOOTER).error != null, "mode mismatch")
        // a preset can never claim to be a built-in one, and unknown keys are dropped (and reported), not kept
        val sneaky = CommunityPresets.checkPreset(preset(""","builtIn":true,"evil":"x","script":"rm -rf"""")).ok!!
        check(!sneaky.json.contains("builtIn") && !sneaky.json.contains("evil") && sneaky.ignoredKeys.containsAll(listOf("evil", "script")), "unknown fields dropped: ${sneaky.ignoredKeys}")
        // out of range, wrong type, unknown button, duplicate, bad bit, too many, oversize, bad text
        val bads = mapOf(
            "tiltRange" to preset(""","tiltRange":5000""").replace(""""tiltRange":120,""", ""), "deadzone type" to preset("").replace("0.05", "\"high\""),
            "NaN-like" to preset("").replace("0.05", "1e999"), "negative" to preset("").replace("120", "-1"),
            "unknown button" to preset(buttons = """[{"id":"launch_missiles","shown":true}]"""), "duplicate button" to preset(buttons = """[{"id":"horn"},{"id":"horn"}]"""),
            "two buttons in one bit" to preset(buttons = """[{"id":"horn","bit":3}]"""), "bit too big" to preset(buttons = """[{"id":"horn","bit":9999999}]"""),
            "too many buttons" to preset(buttons = "[" + (0 until 41).joinToString(",") { """{"id":"horn"}""" } + "]"), "long label" to preset(buttons = """[{"id":"horn","label":"${"x".repeat(40)}"}]"""),
            "control chars" to preset("").replace("My GTA", "My\\u0001GTA"), "no name" to preset("").replace("\"My GTA\"", "\"\""), "wrong schema" to preset("").replace("\"schemaVersion\":1", "\"schemaVersion\":9"),
            "not json" to "<html>", "array" to "[1,2]", "huge" to preset(""","tips":"${"t".repeat(40000)}""""), "mode 7" to preset("").replace("\"mode\":0", "\"mode\":7"),
            "fractional mode" to preset("").replace("\"mode\":0", "\"mode\":0.5"), "tips too long" to preset("").replace("Set steering to 100%", "t".repeat(900)),
        )
        for ((k, v) in bads) check(CommunityPresets.checkPreset(v).ok == null && CommunityPresets.checkPreset(v).error != null, "refused: $k")
        // a plane and a shooter preset with their own buttons work
        check(CommunityPresets.checkPreset("""{"schemaVersion":1,"name":"Plane","mode":1,"buttons":[]}""").ok != null, "plane preset with defaults")
        check(CommunityPresets.checkPreset("""{"schemaVersion":1,"name":"Gun","mode":2,"aimSens":2.5,"wheelPrev":1024,"buttons":[{"id":"jump","shown":true,"bit":1}]}""").let { it.ok != null || Layouts.shooter.none { d -> d.id == "jump" } }, "shooter preset")
    }
    // ---- installed index ----
    run {
        val i = CommunityInstalled(null); check(i.get("a") == null, "nothing installed at first")
        i.put("a", "u123", 2); i.put("b", "u456", 1); i.remove("b")
        val r = CommunityInstalled(i.toJson()); check(r.get("a")!!.localId == "u123" && r.get("a")!!.version == 2 && r.get("b") == null, "round trip")
        check(CommunityInstalled("{{{").get("a") == null && CommunityInstalled("""{"installed":{"x":5,"y":{"local":"","version":1},"z":{"local":"u1","version":"two"}}}""").get("z") == null, "corrupt data is ignored")
    }
    if (failed > 0) { println("$failed FAILED"); System.exit(1) }
    println("ALL PASSED")
}

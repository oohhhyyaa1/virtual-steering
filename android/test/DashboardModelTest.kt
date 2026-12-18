// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\{V2Wire,Telemetry,JsonLite,TelemetryFields,DashboardModel,DashboardTemplates,DashboardRepository}.kt android\test\DashboardModelTest.kt -include-runtime -d dash.jar && java -jar dash.jar
import com.virtualsteering.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun tm(valid: Int, speed: Float = 50f, rpm: Float = 6000f, gear: Int = 3, fuel: Float = 30f, cap: Float = 60f, flags: Int = 0, tyres: FloatArray = floatArrayOf(80f, 81f, 82f, 83f)) =
    Telemetry(valid, 1, 2, speed, rpm, 8000f, gear, fuel, cap, 90f, 100f, tyres, 4, 61234, 62000, 60500, 3, flags, 0.5f, 0.25f, -0.1f)

fun main() {
    // ---- JsonLite ----
    check(JsonLite.parse("""{"a":[1,2.5,"x\n",true,null],"b":{"c":-3}}""").let { (it as Map<*, *>)["b"] == mapOf("c" to -3.0) }, "parse nested")
    check(JsonLite.write(mapOf("k" to listOf(1, 2.5, "q\"uote", true, null))) == """{"k":[1,2.5,"q\"uote",true,null]}""", "write")
    for (bad in listOf("", "{", "[1,", "{\"a\"}", "{\"a\":}", "nul", "\"abc", "[1 2]", "{} x", "[\"\\u12\"]", "{\"a\":1,}")) {
        var threw = false; try { JsonLite.parse(bad) } catch (_: JsonError) { threw = true }; check(threw, "rejects '$bad'")
    }
    check(try { JsonLite.parse("[".repeat(40) + "]".repeat(40)); false } catch (_: JsonError) { true }, "depth limit")
    check(try { JsonLite.parse("\"" + "a".repeat(JsonLite.MAX_LENGTH) + "\""); false } catch (_: JsonError) { true }, "length limit")
    val tricky = mapOf("s" to "tab\t \u0001 ü \\ \"", "n" to 0.1)
    check(JsonLite.parse(JsonLite.write(tricky)) == tricky, "round trip of awkward strings")

    // ---- fields: a missing value is null, never zero ----
    val s = TelemetryFields.get("speed")!!
    check(s.read(tm(0)) == null, "speed not reported -> null")
    check(s.read(tm(Telemetry.SPEED)) == 50f, "speed reported")
    check(TelemetryFields.get("fuelPct")!!.read(tm(Telemetry.FUEL)) == null, "fuel % needs the capacity too")
    check(TelemetryFields.get("fuelPct")!!.read(tm(Telemetry.FUEL or Telemetry.FUEL_CAP)) == 0.5f, "fuel %")
    check(TelemetryFields.get("fuelPct")!!.read(tm(Telemetry.FUEL or Telemetry.FUEL_CAP, cap = 0f)) == null, "no capacity -> null, not infinity")
    check(TelemetryFields.get("tyreRR")!!.read(tm(Telemetry.TYRES)) == 83f, "tyre order")
    check(TelemetryFields.get("abs")!!.read(tm(Telemetry.FLAGS, flags = Telemetry.FLAG_ABS)) == 1f && TelemetryFields.get("tc")!!.read(tm(Telemetry.FLAGS, flags = Telemetry.FLAG_ABS)) == 0f, "flags")
    check(TelemetryFields.get("position")!!.read(tm(Telemetry.POSITION).let { Telemetry(it.valid, 1, 2, 0f, 0f, 0f, 0, 0f, 0f, 0f, 0f, FloatArray(4), 0, 0, 0, 0, 0, 0, 0f, 0f, 0f) }) == null, "position 0 = unknown")
    check(TelemetryFields.get("rpm")!!.read(tm(Telemetry.RPM, rpm = Float.NaN)) == null, "NaN is never shown")
    check(TelemetryFields.all.filter { it.group == FieldGroup.FLIGHT }.all { !it.availableToday && it.read(tm(-1)) == null }, "flight fields exist but read nothing until an adapter does")
    check(TelemetryFields.all.map { it.id }.toSet().size == TelemetryFields.all.size, "unique field ids")
    // units and formats
    check(TelemetryFields.convert(s, 10f, "kmh") == 36f && Math.abs(TelemetryFields.convert(s, 10f, "mph") - 22.3694f) < 1e-3 && TelemetryFields.convert(s, 10f, "mps") == 10f, "speed units")
    check(TelemetryFields.convert(TelemetryFields.get("oilTemp")!!, 100f, "f") == 212f, "temperature units")
    check(TelemetryFields.format(TelemetryFields.get("lapTime")!!, 61234f, "", 0) == "1:01.234", "lap time format")
    check(TelemetryFields.format(TelemetryFields.get("gear")!!, -1f, "", 0) == "R" && TelemetryFields.format(TelemetryFields.get("gear")!!, 0f, "", 0) == "N" && TelemetryFields.format(TelemetryFields.get("gear")!!, 4f, "", 0) == "4", "gear format")
    check(TelemetryFields.format(TelemetryFields.get("throttle")!!, 0.456f, "", 1) == "45.6", "percent format")
    check(TelemetryFields.format(s, 50f, "kmh", 0) == "180", "number format")

    // ---- JSON round trip, validation ----
    val d = DashboardTemplates.build("racing", "d1", "My racing")
    val back = DashboardJson.decode(DashboardJson.encode(d)).dashboard!!
    check(back.name == "My racing" && back.id == "d1" && back.widgets.size == d.widgets.size, "round trip size")
    check(d.widgets.indices.all { i -> val a = d.widgets[i]; val b = back.widgets[i]; a.type == b.type && a.field == b.field && a.label == b.label && Math.abs(a.x - b.x) < 1e-5f && Math.abs(a.w - b.w) < 1e-5f && a.max == b.max }, "round trip widgets")
    check(DashboardJson.decode("{").dashboard == null && DashboardJson.decode("[]").error != null, "garbage rejected")
    check(DashboardJson.decode("""{"schema":"other","version":1,"widgets":[]}""").dashboard == null, "wrong schema")
    check(DashboardJson.decode("""{"schema":"vs-dashboard","version":99,"widgets":[]}""").error!!.contains("newer"), "newer format refused")
    val messy = DashboardJson.decode("""{"schema":"vs-dashboard","version":1,"id":"x","name":"  ${"n".repeat(100)} ","widgets":[
        {"type":"DIGITAL","field":"speed","x":-5,"y":9,"w":7,"h":0,"font":99,"decimals":10},
        {"type":"WARPDRIVE","field":"speed"}, 5, {"type":"BAR","field":"nope","x":0.1,"y":0.1,"w":0.2,"h":0.2},
        {"id":"dup","type":"GEAR","field":"gear"},{"id":"dup","type":"GEAR","field":"gear"}]}""")
    val md = messy.dashboard!!
    check(md.name.length == DashboardLimits.MAX_NAME && md.widgets.size == 4 && messy.warnings.size == 2, "messy: ${md.widgets.size} widgets, ${messy.warnings}")
    check(md.widgets[0].let { it.x in 0f..1f && it.y in 0f..1f && it.w <= 1f && it.h >= DashboardLimits.MIN_SIZE && it.x + it.w <= 1f && it.y + it.h <= 1f && it.fontScale == 3f && it.decimals == 3 }, "values clamped")
    check(md.widgets[1].field == "nope", "an unknown field is kept (it renders as unavailable)")
    check(md.widgets.map { it.id }.toSet().size == md.widgets.size, "ids made unique")
    val many = "{\"schema\":\"vs-dashboard\",\"version\":1,\"widgets\":[" + (1..60).joinToString(",") { """{"type":"GEAR","field":"gear"}""" } + "]}"
    check(DashboardJson.decode(many).dashboard!!.widgets.size == DashboardLimits.MAX_WIDGETS, "widget count limit")
    check(DashboardJson.decode("x".repeat(DashboardLimits.MAX_JSON + 1)).error == "too large", "size limit")

    // ---- geometry ----
    val w0 = Widget("a", WType.DIGITAL, "speed", "SPEED", 0.5f, 0.5f, 0.2f, 0.2f)
    DashboardGeometry.move(w0, 5f, -5f).let { check(it.x == 0.8f && it.y == 0f, "move is kept on screen: ${it.x},${it.y}") }
    DashboardGeometry.resize(w0, 5f, 5f).let { check(it.x + it.w <= 1.0001f && it.y + it.h <= 1.0001f, "resize is kept on screen") }
    DashboardGeometry.resize(w0, -5f, -5f).let { check(it.w == DashboardLimits.MIN_SIZE && it.h == DashboardLimits.MIN_SIZE, "never smaller than the minimum") }
    check(DashboardGeometry.hit(listOf(w0, w0.copy(id = "b", x = 0.55f)), 0.6f, 0.6f)?.id == "b", "top-most widget wins")
    check(DashboardGeometry.hit(listOf(w0), 0.1f, 0.1f) == null, "empty space")
    check(DashboardGeometry.onResizeHandle(w0, 0.7f, 0.7f, 0.05f) && !DashboardGeometry.onResizeHandle(w0, 0.55f, 0.55f, 0.05f), "resize handle")
    // orientation: the same normalized layout fills both landscape and portrait
    DashboardGeometry.toPixels(w0, 2400, 1080).let { check(Math.abs(it[0] - 1200f) < 1e-3 && Math.abs(it[3] - 756f) < 1e-3, "landscape pixels") }
    DashboardGeometry.toPixels(w0, 1080, 2400).let { check(Math.abs(it[0] - 540f) < 1e-3 && Math.abs(it[3] - 1680f) < 1e-3, "portrait pixels") }
    check(DashboardGeometry.snap(0.4321f, 0.05f) in 0.4999f..0.5001f || DashboardGeometry.snap(0.4321f, 0.05f) in 0.4499f..0.4501f, "snap")

    // ---- templates: every one is valid, uses real fields, fits the screen ----
    for (t in DashboardTemplates.all) {
        val dd = DashboardTemplates.build(t.id, "t", t.title)
        check(dd.widgets.all { TelemetryFields.get(it.field) != null }, "template ${t.id} uses known fields")
        check(dd.widgets.all { it.x >= 0f && it.y >= 0f && it.x + it.w <= 1.0001f && it.y + it.h <= 1.0001f }, "template ${t.id} fits the screen")
        check(dd.widgets.map { it.id }.toSet().size == dd.widgets.size, "template ${t.id} unique ids")
        check(DashboardJson.decode(DashboardJson.encode(dd)).dashboard!!.widgets.size == dd.widgets.size, "template ${t.id} survives save/load")
    }
    check(DashboardTemplates.all.size >= 8 && DashboardTemplates.get("blank")!!.build().isEmpty(), "the required templates exist")

    // ---- repository ----
    var seq = 0
    val kv = MemoryStore(); val repo = DashboardRepository(kv) { "id${++seq}" }
    check(repo.list().isEmpty() && repo.defaultId() == DashboardRepository.FACTORY_ID && repo.idFor("forza") == DashboardRepository.FACTORY_ID, "fresh install: factory dashboard")
    val a = repo.create("racing", "Evening race")!!
    val b = repo.create("blank", "Empty")!!
    check(repo.list().map { it.second } == listOf("Evening race", "Empty"), "list")
    // the acceptance path: add a widget, choose its field, move, resize, save, reopen
    var cur = repo.load(a.id)!!
    val added = Widget("n1", WType.GAUGE, "oilTemp", "OIL", 0.1f, 0.1f, 0.3f, 0.3f, max = 150f)
    cur = cur.with(widgets = cur.widgets + added)
    cur = cur.with(widgets = cur.widgets.map { if (it.id == "n1") DashboardGeometry.resize(DashboardGeometry.move(it, 0.2f, 0.1f), 0.1f, 0.05f).copy(field = "engineTemp") else it })
    repo.save(cur)
    val reopened = repo.load(a.id)!!
    val n1 = reopened.widgets.first { it.id == "n1" }
    check(n1.field == "engineTemp" && Math.abs(n1.x - 0.3f) < 1e-4f && Math.abs(n1.w - 0.4f) < 1e-4f && n1.max == 150f && reopened.widgets.size == a.widgets.size + 1, "edit survives close and reopen")
    // and shows live data: the field reads the game's value
    check(TelemetryFields.get(n1.field)!!.read(tm(Telemetry.ENGINE_TEMP)) == 90f, "the saved widget reads live telemetry")
    repo.rename(a.id, "Renamed"); check(repo.load(a.id)!!.name == "Renamed", "rename")
    val dup = repo.duplicate(a.id)!!; check(dup.id != a.id && dup.widgets.size == reopened.widgets.size && repo.list().size == 3, "duplicate")
    repo.setDefault(b.id); check(repo.defaultId() == b.id && repo.idFor("anything") == b.id, "default")
    repo.setForProfile("forza-horizon", a.id); check(repo.idFor("forza-horizon") == a.id && repo.idFor("beamng") == b.id, "per-profile dashboard")
    repo.setForProfile("forza-horizon", DashboardRepository.FACTORY_ID); check(repo.idFor("forza-horizon") == DashboardRepository.FACTORY_ID, "a profile can pick the factory dashboard")
    repo.setForProfile("forza-horizon", a.id)
    repo.delete(a.id); check(repo.load(a.id) == null && repo.list().size == 2 && repo.idFor("forza-horizon") == b.id, "delete falls back to the default")
    repo.delete(b.id); check(repo.defaultId() == DashboardRepository.FACTORY_ID, "deleting the default returns to the factory dashboard")
    repo.delete(DashboardRepository.FACTORY_ID); repo.save(Dashboard(DashboardRepository.FACTORY_ID, "x", emptyList()))
    check(repo.defaultId() == DashboardRepository.FACTORY_ID && repo.list().size == 1, "the factory dashboard cannot be deleted or overwritten")
    repo.duplicate(DashboardRepository.FACTORY_ID)!!.let { check(it.widgets.isNotEmpty() && it.name == "My dashboard", "customize the factory dashboard = start from a racing copy") }
    // corrupt storage is skipped, not fatal
    kv.put("dash.index", """["bad","${dup.id}"]"""); kv.put("dash.bad", "{{{")
    check(repo.list().map { it.first } == listOf(dup.id), "unreadable dashboards are skipped")
    kv.put("dash.index", "garbage"); check(repo.list().isEmpty(), "unreadable index is an empty list")
    // sharing: import never overwrites and validates
    val repo2 = DashboardRepository(MemoryStore()) { "r${++seq}" }
    val ex = repo.export(dup.id)
    check(ex != null && DashboardJson.decode(ex).dashboard!!.widgets.size == dup.widgets.size, "export by id")
    val text = DashboardJson.encode(DashboardTemplates.build("detailed", "src", "Shared"))
    val imp = repo2.import(text); check(imp.dashboard!!.name == "Shared" && imp.dashboard!!.id != "src" && repo2.list().size == 1, "import makes a new dashboard")
    check(repo2.import("not json").dashboard == null && repo2.list().size == 1, "bad import changes nothing")
    for (i in 1..DashboardLimits.MAX_DASHBOARDS) repo2.create("blank", "x$i")
    check(repo2.create("blank", "one too many") == null, "dashboard count limit")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}

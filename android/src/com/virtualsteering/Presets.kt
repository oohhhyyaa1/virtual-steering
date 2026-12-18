package com.virtualsteering

import org.json.JSONArray
import org.json.JSONObject

/** How one on-screen button is set up in a preset. */
data class PresetButton(val id: String, val shown: Boolean, val label: String, val bit: Int)

/**
 * A complete controller setup: steering feel, pedals, rumble and buttons. Built-in game presets ship with the app
 * and can be edited (the edit is saved separately, so "Restore default" always works); user presets are free-form.
 */
data class Preset(
    val id: String,
    val name: String,
    val subtitle: String,
    val mode: Int,
    val tiltRange: Float,
    val touchRange: Float,
    val pitchRange: Float,
    val deadzone: Float,
    val expo: Float,
    val curveType: Int,
    val smoothing: Float,
    val driftComp: Boolean,
    val invertPitch: Boolean,
    val rumbleStrength: Float,
    val buttons: List<PresetButton>,
    val tips: String,
    val builtIn: Boolean = false,
    val aimSens: Float = 1f,      // shooter only
    val aimBoost: Float = 0.12f,  // shooter only
    val wheelPrev: Int = Protocol.D_LEFT,    // shooter only: inside the weapon wheel
    val wheelNext: Int = Protocol.D_RIGHT,
    val wheelPage: Int = 0,
) {
    fun toJson(): JSONObject = JSONObject().apply {
        put("schemaVersion", 1); put("id", id); put("name", name); put("subtitle", subtitle); put("mode", mode)
        put("tiltRange", tiltRange.toDouble()); put("touchRange", touchRange.toDouble()); put("pitchRange", pitchRange.toDouble())
        put("deadzone", deadzone.toDouble()); put("expo", expo.toDouble()); put("curveType", curveType)
        put("smoothing", smoothing.toDouble()); put("driftComp", driftComp); put("invertPitch", invertPitch)
        put("rumbleStrength", rumbleStrength.toDouble()); put("tips", tips)
        put("aimSens", aimSens.toDouble()); put("aimBoost", aimBoost.toDouble())
        put("wheelPrev", wheelPrev); put("wheelNext", wheelNext); put("wheelPage", wheelPage)
        put("buttons", JSONArray().apply {
            for (b in buttons) put(JSONObject().put("id", b.id).put("shown", b.shown).put("label", b.label).put("bit", b.bit))
        })
    }

    fun summary(): String {
        val curve = listOf("soft center", "linear", "aggressive")[curveType.coerceIn(0, 2)]
        if (mode == Protocol.MODE_SHOOTER)
            return "Aim speed ${(aimSens * 100).toInt()}% · aim boost ${(aimBoost * 100).toInt()}% · move dead zone ${(deadzone * 100).toInt()}%"
        return if (mode == Protocol.MODE_PLANE)
            "Yoke ±${tiltRange.toInt()}° · pitch ±${pitchRange.toInt()}° · dead zone ${(deadzone * 100).toInt()}% · $curve"
        else "Tilt ±${tiltRange.toInt()}° · touch ±${touchRange.toInt()}° · dead zone ${(deadzone * 100).toInt()}% · $curve"
    }

    companion object {
        fun fromJson(o: JSONObject, builtIn: Boolean = false): Preset {
            val bs = ArrayList<PresetButton>()
            o.optJSONArray("buttons")?.let { a ->
                for (i in 0 until a.length()) {
                    val b = a.getJSONObject(i)
                    bs += PresetButton(b.getString("id"), b.optBoolean("shown", true), b.optString("label", ""), b.optInt("bit", 0))
                }
            }
            val mode = o.optInt("mode", Protocol.MODE_CAR).coerceIn(0, 2)
            return Preset(
                o.getString("id"), o.optString("name", "Preset"), o.optString("subtitle", ""), mode,
                o.optDouble("tiltRange", 90.0).toFloat().coerceIn(15f, 180f), o.optDouble("touchRange", 270.0).toFloat().coerceIn(90f, 540f),
                o.optDouble("pitchRange", 30.0).toFloat().coerceIn(10f, 60f), o.optDouble("deadzone", 0.03).toFloat().coerceIn(0f, 0.2f),
                o.optDouble("expo", 0.2).toFloat().coerceIn(0f, 1f), o.optInt("curveType", 0).coerceIn(0, 2),
                o.optDouble("smoothing", 0.35).toFloat().coerceIn(0f, 1f), o.optBoolean("driftComp", true), o.optBoolean("invertPitch", false),
                o.optDouble("rumbleStrength", 1.0).toFloat().coerceIn(0.2f, 1.5f), bs, o.optString("tips", ""), builtIn,
                o.optDouble("aimSens", 1.0).toFloat().coerceIn(0.3f, 4f), o.optDouble("aimBoost", 0.12).toFloat().coerceIn(0f, 0.3f),
                o.optInt("wheelPrev", Protocol.D_LEFT), o.optInt("wheelNext", Protocol.D_RIGHT), o.optInt("wheelPage", 0))
        }
    }
}

object Presets {
    private fun b(id: String, label: String, bit: Int, shown: Boolean = true) = PresetButton(id, shown, label, bit)
    private const val P = Protocol.MODE_PLANE
    private const val C = Protocol.MODE_CAR
    private const val S = Protocol.MODE_SHOOTER

    /** Shooter preset: listed buttons as given, every other shooter action hidden. */
    private fun gun(vararg shown: PresetButton): List<PresetButton> {
        val ids = shown.map { it.id }.toSet()
        return shown.toList() + Layouts.shooter.filter { it.id !in ids }.map { PresetButton(it.id, false, "", it.bit) }
    }
    private fun shooterPreset(id: String, name: String, sub: String, sens: Float, buttons: List<PresetButton>, tips: String) =
        Preset(id, name, sub, S, 30f, 270f, 30f, 0.08f, 0.25f, 0, 0.35f, true, false, 1.0f, buttons, tips, aimSens = sens)
    // The standard shooter layout most console shooters start from.
    private fun jump(bit: Int = Protocol.A) = b("jump", "JUMP", bit)
    private fun crouch(bit: Int = Protocol.B, label: String = "CROUCH") = b("crouch", label, bit)
    private fun reload(bit: Int = Protocol.X) = b("reload", "RELOAD", bit)
    private fun run(bit: Int = Protocol.L_THUMB) = b("run", "RUN", bit)
    private val map = b("map", "MAP", Protocol.BACK)
    private val pause = b("pause", "PAUSE", Protocol.START)
    private const val CONTROLLER_TIP = "On the PC, the game must accept a controller (it sees an Xbox controller). " +
        "Swipe the right side or drag FIRE to aim; push the move stick far up to keep running. " +
        "Camera still too slow? Raise Aim speed here, and the controller look sensitivity in the game. " +
        "If the camera won't turn on slow swipes, raise Aim boost; if it drifts, lower it."

    // Buttons every car preset hides unless it uses them.
    private val carIds = listOf("gear_down", "gear_up", "handbrake", "look_back", "horn", "camera", "nitro", "reset", "lights",
        "engine", "pit_limiter", "wipers", "extra", "pause")

    /** Car preset: the listed buttons are shown in this order of importance; every other car button is hidden. */
    private fun car(vararg shown: PresetButton): List<PresetButton> {
        val ids = shown.map { it.id }.toSet()
        return shown.toList() + carIds.filter { it !in ids }.map { PresetButton(it, false, "", defaultBit(C, it)) }
    }

    private fun defaultBit(mode: Int, id: String) = Layouts.buttons(mode).firstOrNull { it.id == id }?.bit ?: 0

    /**
     * Starting points collected from game docs and community controller guides (Dec 2026). Each one's tips say what
     * to set inside the game, because the game's own steering filter stacks with the phone's.
     */
    val builtIns: List<Preset> = listOf(
        Preset("default_car", "Default (car)", "Virtual Steering's own defaults", C, 90f, 270f, 30f, 0.03f, 0.20f, 0, 0.35f, true, false, 1.0f,
            Layouts.car.map { PresetButton(it.id, it.shownByDefault, "", it.bit) },
            "The settings the app starts with. Use this to undo a game preset."),
        Preset("default_plane", "Default (plane)", "Virtual Steering's own defaults", P, 45f, 270f, 30f, 0.03f, 0.30f, 0, 0.35f, true, false, 1.0f,
            Layouts.plane.map { PresetButton(it.id, it.shownByDefault, "", it.bit) },
            "The settings the app starts with for plane mode."),
        Preset("fh6", "Forza Horizon 6", "Arcade open world · auto gears", C, 90f, 270f, 30f, 0.03f, 0.20f, 0, 0.30f, true, false, 1.0f,
            car(b("handbrake", "HANDBRAKE", Protocol.A), b("look_back", "REWIND", Protocol.Y), b("camera", "CAMERA", Protocol.RB),
                b("horn", "HORN", Protocol.L_THUMB), b("gear_down", "GEAR -", Protocol.X, false), b("gear_up", "GEAR +", Protocol.B, false),
                b("pause", "PAUSE", Protocol.START)),
            "Default Xbox layout: RT gas, LT brake/reverse, A handbrake, Y rewind, RB camera.\n" +
            "In game > Settings > Advanced Controls: steering dead zone inside 0–5, outside 100, linearity 50, vibration on. " +
            "If you use manual gears, show GEAR -/+ and check the shift buttons under Change Input Mapping."),
        Preset("fh5", "Forza Horizon 5", "Arcade open world · auto gears", C, 90f, 270f, 30f, 0.03f, 0.20f, 0, 0.30f, true, false, 1.0f,
            car(b("handbrake", "HANDBRAKE", Protocol.A), b("look_back", "REWIND", Protocol.Y), b("camera", "CAMERA", Protocol.RB),
                b("horn", "HORN", Protocol.L_THUMB), b("gear_down", "GEAR -", Protocol.X, false), b("gear_up", "GEAR +", Protocol.B, false),
                b("pause", "PAUSE", Protocol.START)),
            "In game > Settings > Advanced Controls: steering dead zone inside 0–5 (3 removes twitching for many players), " +
            "outside 100, linearity 50. Gas/brake dead zone inside 5, outside 100.\n" +
            "Telemetry: Settings > HUD and Gameplay > Data Out ON, IP 127.0.0.1, port 5300."),
        Preset("gta5", "GTA 5", "Arcade · quick steering", C, 70f, 220f, 30f, 0.04f, 0.15f, 0, 0.25f, true, false, 1.0f,
            car(b("handbrake", "HANDBRAKE", Protocol.RB), b("horn", "HORN", Protocol.L_THUMB), b("look_back", "LOOK BACK", Protocol.R_THUMB),
                b("nitro", "EXIT CAR", Protocol.Y), b("camera", "CAMERA", Protocol.BACK), b("lights", "LIGHTS", Protocol.D_RIGHT),
                b("pit_limiter", "RADIO", Protocol.D_LEFT), b("gear_down", "SHOOT", Protocol.LB), b("reset", "NEXT GUN", Protocol.X),
                b("pause", "PAUSE", Protocol.START)),
            "Cars turn very sharply in GTA, so this preset reaches full lock with less tilt and keeps a small dead zone.\n" +
            "Button names follow the usual GTA V controller layout; check them in Settings > Controls if your version differs."),
        Preset("ats", "American Truck Simulator", "Big wheel · smooth and precise", C, 150f, 540f, 30f, 0.02f, 0.30f, 0, 0.50f, true, false, 0.8f,
            car(b("gear_down", "GEAR -", Protocol.LB), b("gear_up", "GEAR +", Protocol.RB), b("handbrake", "PARK BRAKE", Protocol.A),
                b("horn", "HORN", Protocol.L_THUMB), b("lights", "LIGHTS", Protocol.D_UP), b("engine", "ENGINE", Protocol.D_DOWN),
                b("wipers", "WIPERS", Protocol.D_RIGHT), b("camera", "CAMERA", Protocol.BACK), b("pause", "PAUSE", Protocol.START)),
            "Trucks need lots of slow, precise steering: wide range, heavy smoothing.\n" +
            "In game > Options > Controls: controller type gamepad/joystick (not wheel), steering sensitivity 100%, " +
            "non-linearity 0% (the phone already shapes the curve). Bind each button above in the controls list: press it on the phone."),
        Preset("beamng", "BeamNG.drive", "Soft-body sim · realistic lock", C, 100f, 360f, 30f, 0.02f, 0.20f, 1, 0.30f, true, false, 1.0f,
            car(b("gear_down", "GEAR -", Protocol.LB), b("gear_up", "GEAR +", Protocol.RB), b("handbrake", "HANDBRAKE", Protocol.A),
                b("reset", "RECOVER", Protocol.X), b("camera", "CAMERA", Protocol.BACK), b("horn", "HORN", Protocol.L_THUMB),
                b("pause", "PAUSE", Protocol.START)),
            "Linear curve so BeamNG's own steering filters do the shaping. Check bindings in Options > Controls (press the phone's buttons to assign).\n" +
            "Dashboard/force feedback: Options > Other > OutGauge ON, IP 127.0.0.1, port 4444."),
        Preset("ac", "Assetto Corsa", "Sim racing · manual gears", C, 90f, 450f, 30f, 0.03f, 0.30f, 0, 0.35f, true, false, 1.0f,
            car(b("gear_down", "GEAR -", Protocol.LB), b("gear_up", "GEAR +", Protocol.RB), b("look_back", "LOOK BACK", Protocol.Y),
                b("camera", "CAMERA", Protocol.BACK), b("lights", "LIGHTS", Protocol.D_UP), b("pit_limiter", "PIT LIMITER", Protocol.D_LEFT),
                b("pause", "PAUSE", Protocol.START)),
            "In Content Manager / Controls choose Gamepad. Community starting point: speed sensitivity 60%, steering speed 20%, " +
            "gamma 300%, filter 60%, dead zone 3%; lower the filter if steering feels slow (the phone already smooths).\n" +
            "Bind gear up/down and the others in Controls. Dashboard data works automatically."),
        Preset("acc", "Assetto Corsa Competizione", "GT3 racing · smooth inputs", C, 90f, 450f, 30f, 0.02f, 0.35f, 0, 0.35f, true, false, 1.0f,
            car(b("gear_down", "GEAR -", Protocol.LB), b("gear_up", "GEAR +", Protocol.RB), b("lights", "LIGHTS", Protocol.D_UP),
                b("wipers", "WIPERS", Protocol.D_RIGHT), b("pit_limiter", "PIT LIMITER", Protocol.D_LEFT), b("look_back", "LOOK BACK", Protocol.Y),
                b("pause", "PAUSE", Protocol.START)),
            "Controls > Controller: community gamepad values are dead zone ~8%, speed sensitivity ~50%, steer filter ~80–85%, " +
            "steer speed ~45%, gamma 1.5–2.2. With phone steering start with a lower dead zone and filter, then adjust.\n" +
            "Bind gears, lights, wipers and pit limiter in Controls. ACC telemetry isn't supported yet."),
        Preset("msfs", "Microsoft Flight Simulator", "2020 / 2024 · yoke", P, 45f, 270f, 30f, 0.03f, 0.35f, 0, 0.40f, true, false, 0.8f,
            listOf(b("flaps_up", "FLAPS UP", Protocol.LB), b("flaps_down", "FLAPS DN", Protocol.RB), b("parking", "BRAKES", Protocol.X),
                b("gear", "GEAR", Protocol.D_UP), b("trim_up", "TRIM UP", Protocol.D_LEFT), b("trim_down", "TRIM DN", Protocol.D_RIGHT),
                b("view", "VIEW", Protocol.BACK), b("spoilers", "SPOILERS", Protocol.R_THUMB, false), b("autopilot", "AUTOPILOT", Protocol.Y, false),
                b("lights", "LIGHTS", Protocol.B, false), b("pause", "PAUSE", Protocol.START)),
            "Default MSFS gamepad preset: left stick pitch/roll, bumpers flaps, X wheel brakes, but rudder on the triggers.\n" +
            "In Controls, duplicate the Xbox preset, then bind RT to throttle, LT to wheel brakes and the right stick X to rudder " +
            "(the phone sends throttle on RT, brakes on LT, rudder on the right stick). Change sensitivity in small steps (about 5%)."),
        shooterPreset("default_shooter", "Default (shooter)", "Standard shooter controls", 1.0f,
            Layouts.shooter.map { PresetButton(it.id, it.shownByDefault, "", it.bit) },
            "The standard layout most shooters use: jump, crouch, reload, run, switch gun, grenade, melee. $CONTROLLER_TIP"),
        shooterPreset("cod", "Call of Duty", "Modern Warfare · Warzone · Black Ops", 1.1f,
            gun(jump(), crouch(label = "CROUCH/SLIDE"), reload(), run(), b("switch", "SWITCH GUN", Protocol.Y),
                b("grenade", "LETHAL", Protocol.RB), b("ability", "TACTICAL", Protocol.LB), b("melee", "MELEE", Protocol.R_THUMB),
                b("ping", "PING", Protocol.D_UP, false), map, pause),
            "Matches the Default button layout in Settings > Controller. Hold CROUCH to go prone. $CONTROLLER_TIP"),
        shooterPreset("apex", "Apex Legends", "Battle royale · abilities", 1.0f,
            gun(jump(), crouch(), reload(), run(), b("switch", "SWITCH GUN", Protocol.Y), b("ability", "TACTICAL", Protocol.LB),
                b("ultimate", "ULTIMATE", Protocol.LB or Protocol.RB), b("ping", "PING", Protocol.RB), b("item", "GRENADE", Protocol.D_RIGHT),
                b("heal", "HEAL", Protocol.D_UP), b("melee", "MELEE", Protocol.R_THUMB), map, pause),
            "Matches Apex's Default button layout: tactical LB, ultimate LB+RB, ping RB, grenade D-pad right, heal D-pad up. $CONTROLLER_TIP"),
        shooterPreset("fortnite", "Fortnite", "Zero Build / combat", 1.0f,
            gun(jump(), crouch(Protocol.R_THUMB), reload(), run(), b("switch", "NEXT GUN", Protocol.RB), b("ability", "PREV GUN", Protocol.LB),
                b("grenade", "BUILD/EDIT", Protocol.B, false), b("emote", "EMOTE", Protocol.D_DOWN, false), map, pause),
            "Fortnite has several controller layouts and they changed over time. In Settings > Controller pick a combat layout; " +
            "if a button does something else, rename it here. $CONTROLLER_TIP"),
        shooterPreset("halo", "Halo Infinite", "Arena · campaign", 1.0f,
            gun(jump(), crouch(label = "CROUCH/SLIDE"), reload(), run(), b("switch", "SWITCH GUN", Protocol.Y),
                b("grenade", "GRENADE", Protocol.LB), b("ability", "EQUIPMENT", Protocol.RB), b("melee", "MELEE", Protocol.R_THUMB), map, pause),
            "Matches Halo Infinite's Default layout (not Legacy): grenade LB, equipment RB, melee right stick. $CONTROLLER_TIP"),
        shooterPreset("battlefield", "Battlefield", "Battlefield 6 · 2042", 1.0f,
            gun(jump(), crouch(label = "CROUCH/PRONE"), reload(), run(), b("switch", "SWITCH GUN", Protocol.Y),
                b("grenade", "GRENADE", Protocol.RB), b("ability", "PRONE", Protocol.LB, false), b("melee", "MELEE", Protocol.R_THUMB), map, pause),
            "Crouch toggles on CROUCH; hold it to go prone. Battlefield has several controller presets: check Settings > Controller. $CONTROLLER_TIP"),
        shooterPreset("overwatch", "Overwatch 2", "Hero shooter · abilities", 0.9f,
            gun(jump(), crouch(), reload(), b("ability", "ABILITY 1", Protocol.LB), b("grenade", "ABILITY 2", Protocol.RB),
                b("switch", "ULTIMATE", Protocol.Y), b("melee", "MELEE", Protocol.R_THUMB), b("run", "RUN", Protocol.L_THUMB, false), pause),
            "Abilities on LB / RB and ultimate on Y. Overwatch has no sprint, so RUN is hidden. $CONTROLLER_TIP"),
        Preset("watchdogs_car", "Watch Dogs", "Watch Dogs 2 · Legion · driving", C, 70f, 220f, 30f, 0.04f, 0.15f, 0, 0.25f, true, false, 1.0f,
            car(b("handbrake", "HANDBRAKE", Protocol.B), b("nitro", "EXIT CAR", Protocol.Y), b("camera", "HACK", Protocol.RB),
                b("look_back", "LOOK BACK", Protocol.R_THUMB), b("horn", "HORN", Protocol.L_THUMB), b("pause", "PAUSE", Protocol.START)),
            "Watch Dogs driving: RT gas, LT brake/reverse. Button names are a starting point; check Options > Controls. " +
            "Tap ON FOOT on the controller screen when you leave the car."),
        shooterPreset("gta5_foot", "GTA 5", "Third-person shooting · sprint · cover", 1.0f,
            gun(b("jump", "JUMP", Protocol.X), b("crouch", "STEALTH", Protocol.L_THUMB), b("reload", "RELOAD", Protocol.B),
                b("run", "SPRINT", Protocol.A), b("switch", "ENTER", Protocol.Y), b("grenade", "COVER", Protocol.RB),
                b("wheel", "WEAPONS", Protocol.LB), b("wheel2", "CHARACTER", Protocol.D_DOWN), b("ping", "PHONE", Protocol.D_UP),
                b("item", "TALK", Protocol.D_RIGHT), b("special", "SPECIAL", Protocol.L_THUMB or Protocol.R_THUMB),
                b("melee", "LOOK BACK", Protocol.R_THUMB), b("map", "CAMERA", Protocol.BACK), pause),
            "GTA V's controller layout on foot: A sprint, X jump, B reload, RB cover, Y enter vehicle.\n" +
            "Hold WEAPONS and a wheel appears: slide that finger, or tap the wheel with the other hand, to pick a slot. " +
            "PREV / NEXT change the gun inside the slot. Let go to take it. CHARACTER works the same way. $CONTROLLER_TIP"),
        shooterPreset("rdr2", "Red Dead Redemption 2", "On foot · Dead Eye · cover", 1.0f,
            gun(b("jump", "JUMP", Protocol.X), b("crouch", "CROUCH", Protocol.L_THUMB), b("reload", "RELOAD", Protocol.B),
                b("run", "SPRINT", Protocol.A), b("switch", "INTERACT", Protocol.Y), b("grenade", "COVER", Protocol.RB),
                b("wheel", "WEAPONS", Protocol.LB), b("melee", "DEAD EYE", Protocol.R_THUMB),
                b("special", "EAGLE EYE", Protocol.L_THUMB or Protocol.R_THUMB), b("ping", "WHISTLE", Protocol.D_UP),
                b("heal", "JOURNAL", Protocol.D_LEFT), b("item", "SATCHEL", Protocol.D_RIGHT), b("emote", "RADAR", Protocol.D_DOWN, false),
                b("map", "CAMERA", Protocol.BACK), pause),
            "RDR2's default controller layout: A sprint (tap to run faster), X jump, B reload / melee, RB cover.\n" +
            "Hold WEAPONS and a wheel appears: slide that finger, or tap the wheel with the other hand, to pick a slot. " +
            "PREV / NEXT change the weapon inside the slot, PAGE switches between weapons, items and horse. Let go to take it.\n" +
            "While aiming, DEAD EYE slows time. SATCHEL and JOURNAL: hold. Tap HORSE at the top when you ride. $CONTROLLER_TIP")
            .copy(wheelPrev = Protocol.LT, wheelNext = Protocol.RT, wheelPage = Protocol.RB),
        shooterPreset("rdr2_horse", "RDR2: Horse", "Riding · wagons · shooting from the saddle", 1.0f,
            gun(b("jump", "JUMP", Protocol.X), b("crouch", "CALM", Protocol.L_THUMB), b("reload", "BRAKE", Protocol.RB),
                b("run", "SPUR", Protocol.A), b("switch", "DISMOUNT", Protocol.Y), b("wheel", "WEAPONS", Protocol.LB),
                b("melee", "DEAD EYE", Protocol.R_THUMB), b("special", "EAGLE EYE", Protocol.L_THUMB or Protocol.R_THUMB),
                b("ping", "WHISTLE", Protocol.D_UP), b("extra2", "RELOAD", Protocol.B),
                b("heal", "JOURNAL", Protocol.D_LEFT), b("item", "SATCHEL", Protocol.D_RIGHT), b("map", "CAMERA", Protocol.BACK), pause),
            "Riding: the move stick steers the horse. Tap SPUR to speed up, hold it to keep the pace; BRAKE slows and stops; " +
            "CALM settles a scared horse; JUMP clears fences. AIM and FIRE shoot from the saddle.\n" +
            "The horse page of the weapon wheel is under PAGE. Tap ON FOOT when you get off. $CONTROLLER_TIP")
            .copy(wheelPrev = Protocol.LT, wheelNext = Protocol.RT, wheelPage = Protocol.RB),
        shooterPreset("watchdogs", "Watch Dogs", "Watch Dogs 2 · Legion · hacking", 1.0f,
            gun(jump(), crouch(label = "COVER"), reload(), run(), b("switch", "SWITCH GUN", Protocol.Y),
                b("grenade", "HACK", Protocol.RB), b("wheel", "GADGETS", Protocol.LB), b("melee", "TAKEDOWN", Protocol.R_THUMB),
                b("ping", "PHONE", Protocol.D_UP, false), map, pause),
            "Starting point for Watch Dogs 2 and Legion (the layouts differ between games): A jump/parkour, B cover, X reload, " +
            "RB hack. Check Options > Controls and rename buttons here if needed. $CONTROLLER_TIP"),
    ).map { it.copy(builtIn = true) }

    /** Games with two ways of playing (car or horse, and on foot): the controller screen offers a one-tap switch between the two. */
    private val pairs = mapOf("gta5" to "gta5_foot", "gta5_foot" to "gta5", "watchdogs" to "watchdogs_car", "watchdogs_car" to "watchdogs",
        "rdr2" to "rdr2_horse", "rdr2_horse" to "rdr2")

    /** The other half of the active preset (car <-> shooter), or null if the active preset has none. */
    fun pairOf(s: Settings): Preset? {
        val other = pairs[current(s)?.id ?: return null] ?: return null
        return games(s).firstOrNull { it.id == other }
    }
    private fun current(s: Settings): Preset? {
        val active = s.activePreset.ifEmpty { return null }
        return games(s).firstOrNull { it.name == active && it.mode == s.mode }
    }
    /** What the switch button says: where it takes you. */
    fun swapLabel(s: Settings): String? = when (pairOf(s)?.id) {
        null -> null
        "rdr2_horse" -> "HORSE"
        "gta5", "watchdogs_car" -> "DRIVE"
        else -> "ON FOOT"
    }

    /**
     * Switches to the other half. The half being left is remembered with every change made while playing (aim speed,
     * buttons, positions), so switching back and forth never resets anything. Returns the preset now active.
     */
    fun swap(s: Settings): Preset? {
        val cur = current(s) ?: return null
        val next = pairOf(s) ?: return null
        s.setPresetStore(liveKey(s, cur.id), JSONObject().put("preset", capture(s, cur.id, cur.name, cur.subtitle, cur.tips).toJson()).put("layout", s.layout).toString())
        val sameMode = cur.mode == next.mode
        val sens = s.aimSens; val boost = s.aimBoost
        val live = runCatching { JSONObject(s.presetStore(liveKey(s, next.id))) }.getOrNull()
        val p = live?.optJSONObject("preset")?.let { runCatching { Preset.fromJson(it, true) }.getOrNull() } ?: next
        write(s, p)
        live?.let { s.layout = it.optString("layout", "") }
        if (sameMode) { s.aimSens = sens; s.aimBoost = boost }   // horse and on foot share the camera feel
        return next
    }
    private fun liveKey(s: Settings, id: String) = "live.${s.profileId}.$id"
    private fun forget(s: Settings, id: String) {
        s.setPresetStore(liveKey(s, id), "")
        pairs[id]?.let { s.setPresetStore(liveKey(s, it), "") }
    }

    private const val REV = 2
    /**
     * 1.3.4 reworked the GTA 5 and RDR2 presets (weapon wheel, more buttons) and made aim speed faster. Whoever is
     * already using one gets the new version once; an edited preset is left alone.
     */
    fun refreshOnce(s: Settings) {
        if (s.mode != Protocol.MODE_SHOOTER || s.presetRev >= REV) return
        s.presetRev = REV
        val cur = current(s) ?: return
        if (cur.id in setOf("gta5_foot", "rdr2", "watchdogs") && !isEdited(s, cur.id)) apply(s, cur)
    }

    // ---------- storage ----------
    private fun overrides(s: Settings): JSONObject = try { JSONObject(s.presetStore("overrides")) } catch (_: Exception) { JSONObject() }
    private fun users(s: Settings): JSONArray = try { JSONArray(s.presetStore("user")) } catch (_: Exception) { JSONArray() }

    /** Built-ins with the user's edits applied. */
    fun games(s: Settings): List<Preset> {
        val o = overrides(s)
        return builtIns.map { d -> o.optJSONObject(d.id)?.let { runCatching { Preset.fromJson(it, true).copy(id = d.id) }.getOrNull() } ?: d }
    }
    fun isEdited(s: Settings, id: String) = overrides(s).has(id)
    fun user(s: Settings): List<Preset> {
        val a = users(s)
        return (0 until a.length()).mapNotNull { runCatching { Preset.fromJson(a.getJSONObject(it)) }.getOrNull() }
    }
    fun all(s: Settings) = games(s) + user(s)

    fun save(s: Settings, p: Preset) {
        if (p.builtIn) {
            val o = overrides(s); o.put(p.id, p.toJson()); s.setPresetStore("overrides", o.toString())
        } else {
            val list = user(s).filter { it.id != p.id } + p
            s.setPresetStore("user", JSONArray().apply { list.forEach { put(it.toJson()) } }.toString())
        }
    }
    fun restoreDefault(s: Settings, id: String) {
        val o = overrides(s); o.remove(id); s.setPresetStore("overrides", o.toString())
    }
    fun delete(s: Settings, id: String) {
        s.setPresetStore("user", JSONArray().apply { user(s).filter { it.id != id }.forEach { put(it.toJson()) } }.toString())
    }
    fun newId() = "u" + System.currentTimeMillis().toString(36)

    /** Everything as one JSON text, for backup / sharing through the clipboard. */
    fun export(s: Settings): String = JSONObject().put("schemaVersion", 1).put("virtualSteeringPresets", JSONArray().apply {
        user(s).forEach { put(it.toJson()) }
        games(s).filter { isEdited(s, it.id) }.forEach { put(it.toJson().put("builtIn", true)) }
    }).toString(2)

    /** Imports presets from [text]; returns how many, or -1 if it isn't preset data. */
    fun import(s: Settings, text: String): Int = try {
        val root = JSONObject(text)
        val arr = root.optJSONArray("virtualSteeringPresets") ?: JSONArray().put(root)
        var n = 0
        for (i in 0 until arr.length()) {
            val o = arr.getJSONObject(i)
            val bi = o.optBoolean("builtIn", false) && builtIns.any { it.id == o.optString("id") }
            val p = Preset.fromJson(o, bi)
            save(s, if (bi) p else p.copy(id = newId() + i))
            n++
        }
        n
    } catch (_: Exception) { -1 }

    // ---------- apply / capture ----------
    /** Writes the preset into the current profile's settings (switching car/plane mode if needed). */
    fun apply(s: Settings, p: Preset) { forget(s, p.id); write(s, p) }

    private fun write(s: Settings, p: Preset) {
        s.mode = p.mode
        s.setRangeFor(false, p.tiltRange)
        s.setRangeFor(true, p.touchRange)
        s.pitchRange = p.pitchRange
        s.deadzone = p.deadzone
        s.expo = p.expo
        s.curveType = p.curveType
        s.smoothing = p.smoothing
        s.driftComp = p.driftComp
        s.invertPitch = p.invertPitch
        s.rumbleStrength = p.rumbleStrength
        if (p.mode == Protocol.MODE_SHOOTER) {
            s.aimSens = p.aimSens; s.aimBoost = p.aimBoost
            s.wheelPrev = p.wheelPrev; s.wheelNext = p.wheelNext; s.wheelPage = p.wheelPage
        }
        for (def in Layouts.buttons(p.mode)) {
            // A preset saved by an older version doesn't know the newer buttons: keep those hidden.
            val pb = p.buttons.firstOrNull { it.id == def.id } ?: PresetButton(def.id, false, "", def.bit)
            s.setButtonShown(def, pb.shown)
            s.setButtonLabel(def, if (pb.label.isEmpty() || pb.label == def.label) "" else pb.label)
            s.setButtonBit(def, pb.bit)
        }
        s.layout = ""   // the button set may change: drop custom positions so nothing overlaps
        s.activePreset = p.name
    }

    /** The current settings as a preset. */
    fun capture(s: Settings, id: String, name: String, subtitle: String = "My setup", tips: String = ""): Preset = Preset(
        id, name, subtitle, s.mode, s.rangeFor(false), s.rangeFor(true), s.pitchRange, s.deadzone, s.expo, s.curveType, s.smoothing,
        s.driftComp, s.invertPitch, s.rumbleStrength,
        Layouts.buttons(s.mode).map { PresetButton(it.id, s.buttonShown(it), s.buttonLabel(it), s.buttonBit(it)) }, tips,
        aimSens = s.aimSens, aimBoost = s.aimBoost, wheelPrev = s.wheelPrev, wheelNext = s.wheelNext, wheelPage = s.wheelPage)
}

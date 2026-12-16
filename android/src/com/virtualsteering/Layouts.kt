package com.virtualsteering

/** An on-screen button: what it sends, its default name, and whether it shows up before the user customizes. */
data class ButtonDef(val id: String, val label: String, val bit: Int, val shownByDefault: Boolean = true)

object Layouts {
    val car = listOf(
        ButtonDef("gear_down", "GEAR −", Protocol.LB),
        ButtonDef("gear_up", "GEAR +", Protocol.RB),
        ButtonDef("handbrake", "HANDBRAKE", Protocol.A),
        ButtonDef("look_back", "LOOK BACK", Protocol.Y),
        ButtonDef("horn", "HORN", Protocol.L_THUMB),
        ButtonDef("camera", "CAMERA", Protocol.BACK, shownByDefault = false),
        ButtonDef("nitro", "NITRO", Protocol.B, shownByDefault = false),
        ButtonDef("reset", "RESET", Protocol.X, shownByDefault = false),
        ButtonDef("lights", "LIGHTS", Protocol.D_UP, shownByDefault = false),
        ButtonDef("engine", "ENGINE", Protocol.D_DOWN, shownByDefault = false),
        ButtonDef("pit_limiter", "PIT LIMITER", Protocol.D_LEFT, shownByDefault = false),
        ButtonDef("wipers", "WIPERS", Protocol.D_RIGHT, shownByDefault = false),
        ButtonDef("extra", "EXTRA", Protocol.R_THUMB, shownByDefault = false),
        ButtonDef("pause", "PAUSE", Protocol.START),
    )

    val plane = listOf(
        ButtonDef("flaps_up", "FLAPS UP", Protocol.D_UP),
        ButtonDef("flaps_down", "FLAPS DN", Protocol.D_DOWN),
        ButtonDef("gear", "GEAR", Protocol.X),
        ButtonDef("trim_up", "TRIM UP", Protocol.Y),
        ButtonDef("trim_down", "TRIM DN", Protocol.B),
        ButtonDef("spoilers", "SPOILERS", Protocol.R_THUMB, shownByDefault = false),
        ButtonDef("view", "VIEW", Protocol.BACK, shownByDefault = false),
        ButtonDef("parking", "PARK BRAKE", Protocol.A, shownByDefault = false),
        ButtonDef("autopilot", "AUTOPILOT", Protocol.D_LEFT, shownByDefault = false),
        ButtonDef("lights", "LIGHTS", Protocol.D_RIGHT, shownByDefault = false),
        ButtonDef("pause", "PAUSE", Protocol.START),
    )

    fun buttons(mode: Int) = if (mode == Protocol.MODE_PLANE) plane else car
}

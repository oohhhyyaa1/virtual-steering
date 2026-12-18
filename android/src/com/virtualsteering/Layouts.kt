package com.virtualsteering

/**
 * An on-screen button: what it sends, its default name, and whether it shows up before the user customizes.
 * [slot]: where shooter mode puts it: 0 top row, 1 round button next to FIRE, 2 next to the move stick.
 * [wheel]: holding it opens a radial menu in the game, so the phone shows a wheel to pick from.
 */
data class ButtonDef(val id: String, val label: String, val bit: Int, val shownByDefault: Boolean = true, val slot: Int = 0,
                     val wheel: Boolean = false)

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

    /** Shooter actions. FIRE and AIM are fixed (right and left trigger); everything here can be renamed or re-mapped. */
    val shooter = listOf(
        ButtonDef("jump", "JUMP", Protocol.A, slot = 1),
        ButtonDef("crouch", "CROUCH", Protocol.B, slot = 1),
        ButtonDef("reload", "RELOAD", Protocol.X, slot = 1),
        ButtonDef("run", "RUN", Protocol.L_THUMB, slot = 2),
        ButtonDef("switch", "SWITCH GUN", Protocol.Y),
        ButtonDef("wheel", "WEAPONS", Protocol.LB, shownByDefault = false, wheel = true),
        ButtonDef("wheel2", "WHEEL 2", Protocol.D_DOWN, shownByDefault = false, wheel = true),
        ButtonDef("grenade", "GRENADE", Protocol.RB),
        ButtonDef("ability", "ABILITY", Protocol.LB),
        ButtonDef("melee", "MELEE", Protocol.R_THUMB),
        ButtonDef("ultimate", "ULTIMATE", Protocol.LB or Protocol.RB, shownByDefault = false),
        ButtonDef("ping", "PING", Protocol.D_UP, shownByDefault = false),
        ButtonDef("heal", "HEAL", Protocol.D_LEFT, shownByDefault = false),
        ButtonDef("item", "ITEM", Protocol.D_RIGHT, shownByDefault = false),
        ButtonDef("emote", "EMOTE", Protocol.D_DOWN, shownByDefault = false),
        ButtonDef("special", "SPECIAL", Protocol.L_THUMB or Protocol.R_THUMB, shownByDefault = false),
        ButtonDef("extra1", "EXTRA 1", Protocol.Y, shownByDefault = false),
        ButtonDef("extra2", "EXTRA 2", Protocol.B, shownByDefault = false),
        ButtonDef("map", "MAP", Protocol.BACK),
        ButtonDef("pause", "PAUSE", Protocol.START),
    )

    fun buttons(mode: Int) = when (mode) { Protocol.MODE_PLANE -> plane; Protocol.MODE_SHOOTER -> shooter; else -> car }
}

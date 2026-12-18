package com.virtualsteering

/**
 * Who is touching what, and who owns the camera, for the multi-touch controller. Pure Kotlin so the rules can be tested
 * without a phone (android/test/TouchOwnershipTest.kt). [T] is the control type ([ControlView]'s Ctl).
 *
 * Rules, each from a real bug:
 *  - a finger belongs to the control it went down on until it lifts; moving off the control does not change that;
 *  - lifting one finger releases its control only if no other finger is still on it;
 *  - only ONE finger drives the camera. AIM takes the camera over from FIRE; FIRE only gets it when nobody has it. Another
 *    aim/fire finger must not move the camera or stop it when it lifts;
 *  - [clear] (cancel, focus loss, rotation) forgets every finger and the camera owner.
 */
class TouchOwnership<T : Any> {
    private val byPointer = HashMap<Int, T>()
    private var aimOwner = NONE

    fun down(pointerId: Int, control: T) { byPointer[pointerId] = control }
    fun controlOf(pointerId: Int): T? = byPointer[pointerId]
    fun pointerIds(): List<Int> = byPointer.keys.toList()
    fun controls(): Collection<T> = byPointer.values
    /** True while at least one finger is on [control]. */
    fun holds(control: T) = byPointer.values.any { it === control }

    /** A finger lifted: returns the control it was on (null if it was on none). Use [holds] to see if others remain. */
    fun up(pointerId: Int): T? = byPointer.remove(pointerId)

    fun clear() { byPointer.clear(); aimOwner = NONE }

    /**
     * A finger went down on an aim or fire control. True if it now drives the camera (the caller then starts that finger
     * from rest); false if another finger keeps it. [isAim]: the AIM area wins over FIRE.
     */
    fun claimAim(pointerId: Int, isAim: Boolean): Boolean {
        if (isAim || aimOwner == NONE || !byPointer.containsKey(aimOwner)) { aimOwner = pointerId; return true }
        return false
    }
    fun isAimOwner(pointerId: Int) = pointerId == aimOwner
    /** True if [pointerId] was the camera owner (the caller then zeroes the look input). */
    fun releaseAim(pointerId: Int): Boolean { if (pointerId != aimOwner) return false; aimOwner = NONE; return true }
    fun clearAim() { aimOwner = NONE }

    private companion object { const val NONE = -1 }
}

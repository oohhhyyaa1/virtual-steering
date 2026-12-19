package com.virtualsteering

import kotlin.math.abs

/**
 * What the phone's vibrator plays, and when to start it. Pure Kotlin (tests: android/test/HapticPlanTest.kt).
 *
 * Patterns come from the PC in FEEDBACK2 (HapticPattern in ForceFeedback.h). Unknown numbers play as STEADY, so a newer PC
 * works with this phone and an older phone works with a newer PC.
 *
 * The old code re-issued a vibration every 100 ms, which cut every waveform off after 100 ms: an ABS "pulse train" never
 * got past its second pulse and the engine buzz restarted constantly. The planner lets an effect finish, restarts it only
 * when it has run out or the situation really changed, and plays one-shot events (click, impact) once per occurrence.
 */
object HapticPlan {
    const val STEADY = 0; const val PULSES = 1; const val BUZZ = 2; const val CLICK = 3; const val IMPACT = 4; const val ROUGH = 5; const val SLIP = 6

    /** Alternating off/on timings in ms (first entry 0 = start now) and the amplitude of each segment as a share of [amp]. */
    class Wave(val timings: LongArray, val share: FloatArray) { val lengthMs: Long get() = timings.sum() }

    fun isOneShot(pattern: Int) = pattern == CLICK || pattern == IMPACT

    /** The user's own patterns (CustomHaptics) that replace a built-in one. Swapped as a whole, so the planner never sees a half-built map. */
    @Volatile private var overrides: Map<Int, Wave> = emptyMap()
    fun install(map: Map<Int, Wave>) { overrides = map }

    /** The wave actually played for [pattern]: the user's replacement if there is one, else the built-in. */
    fun wave(pattern: Int): Wave = overrides[pattern] ?: builtIn(pattern)

    fun builtIn(pattern: Int): Wave = when (pattern) {
        PULSES -> Wave(longArrayOf(0, 35, 25, 35, 25, 40), floatArrayOf(0f, 1f, 0f, 1f, 0f, 1f))                   // ABS: sharp pulses with gaps
        BUZZ -> Wave(longArrayOf(0, 20, 12, 20, 12, 20, 12, 20, 12, 20), floatArrayOf(0f, 1f, .25f, 1f, .25f, 1f, .25f, 1f, .25f, 1f))   // engine
        CLICK -> Wave(longArrayOf(0, 18), floatArrayOf(0f, 1f))                                                   // gear shift: a tick
        IMPACT -> Wave(longArrayOf(0, 60, 30, 40), floatArrayOf(0f, 1f, .5f, .25f))                               // crash: hard hit, short tail
        SLIP -> Wave(longArrayOf(0, 60, 25, 60, 25, 60), floatArrayOf(0f, .6f, 0f, .85f, 0f, 1f))                  // tyres sliding: a swelling rhythm
        ROUGH -> Wave(longArrayOf(0, 22, 9, 14, 17, 26, 8, 18), floatArrayOf(0f, 1f, .33f, .66f, .2f, 1f, .25f, .75f))   // kerb / off-road: irregular
        else -> Wave(longArrayOf(0, 160), floatArrayOf(0f, 1f))                                                   // steady
    }

    sealed class Action {
        object None : Action()
        object Cancel : Action()
        class Start(val pattern: Int, val amp: Int) : Action()
    }

    /** Decides per frame from the PC. Call [next] for every frame; apply what it returns. */
    class Planner {
        private var active = false
        private var pattern = STEADY
        private var amp = 0
        private var endAt = 0L
        private var latched = false     // a one-shot has been played for the current occurrence

        fun next(level: Int, pat: Int, nowMs: Long): Action {
            if (level < 8) {
                latched = false
                if (!active) return Action.None
                active = false
                return Action.Cancel
            }
            val p = if (pat in STEADY..SLIP) pat else STEADY
            if (active && nowMs >= endAt) active = false
            if (isOneShot(p)) {
                if (latched && p == pattern) return Action.None          // same occurrence still being signalled
                latched = true
            } else {
                latched = false
                // Let a running one-shot (a crash) finish instead of cutting it short with the engine buzz.
                if (active && isOneShot(pattern)) return Action.None
                if (active && p == pattern) {
                    val big = abs(level - amp) >= maxOf(16, amp / 4)
                    // Keep the running waveform unless it is nearly over (then chain the next one without a gap).
                    if (!big && nowMs < endAt - OVERLAP_MS) return Action.None
                }
            }
            active = true; pattern = p; amp = level
            endAt = nowMs + wave(p).lengthMs
            return Action.Start(p, level)
        }
    }

    private const val OVERLAP_MS = 25L
}

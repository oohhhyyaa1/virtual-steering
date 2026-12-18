package com.virtualsteering

import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.StateListDrawable
import android.view.Gravity
import android.widget.LinearLayout
import android.widget.TextView

/** Shared colors and small builders so the connect screen and dialogs look consistent. */
object Ui {
    // Virtual Steering 2.0 palette (same as Studio): midnight surfaces, electric blue / cyan accents,
    // green = healthy / gas, orange = warnings / RPM, red = brake / critical.
    /** AMOLED mode: surfaces are pure black (pixels off) and only outlines, text and accents light up. */
    @Volatile var amoled = false
    val BG_TOP get() = if (amoled) Color.BLACK else Color.rgb(16, 19, 25)          // #101319 near-black, faint blue
    val BG_BOTTOM get() = if (amoled) Color.BLACK else Color.rgb(8, 10, 13)        // #080A0D
    val CARD get() = if (amoled) Color.BLACK else Color.rgb(20, 24, 31)            // #14181F
    val RAISED get() = if (amoled) Color.BLACK else Color.rgb(29, 34, 43)          // #1D222B
    val CARD_STROKE get() = if (amoled) Color.argb(72, 255, 255, 255) else Color.argb(42, 255, 255, 255)
    val TEAL = Color.rgb(16, 185, 138)          // #10B98A selection / primary action
    val TEAL_DARK = Color.rgb(11, 150, 112)
    val SELECTED_FILL = Color.argb(34, 16, 185, 138)
    val ACCENT = Color.rgb(0, 213, 255)         // #00D5FF cyan
    val ACCENT_DARK = Color.rgb(36, 168, 255)   // #24A8FF electric blue
    val GAS = Color.rgb(124, 255, 107)          // #7CFF6B
    val BRAKE = Color.rgb(255, 65, 75)          // #FF414B
    val TEXT = Color.rgb(242, 246, 252)         // #F2F6FC
    val TEXT_DIM = Color.rgb(130, 144, 164)     // #8290A4
    val WARN = Color.rgb(255, 170, 54)          // #FFAA36

    fun dp(c: Context, v: Float) = (v * c.resources.displayMetrics.density)

    /** Flat box with an optional hairline border. Square corners everywhere, like the Studio. */
    fun box(c: Context, fill: Int, stroke: Int = 0, strokeDp: Float = 1f) =
        GradientDrawable().apply {
            setColor(fill)
            if (stroke != 0) setStroke(dp(c, strokeDp).toInt(), stroke)
        }

    /** Soft press feedback: shrinks slightly while held, springs back on release. */
    fun pressable(v: android.view.View) {
        v.setOnTouchListener { view, e ->
            when (e.actionMasked) {
                android.view.MotionEvent.ACTION_DOWN -> view.animate().scaleX(0.97f).scaleY(0.97f).setDuration(90).start()
                android.view.MotionEvent.ACTION_UP, android.view.MotionEvent.ACTION_CANCEL ->
                    view.animate().scaleX(1f).scaleY(1f).setDuration(220)
                        .setInterpolator(android.view.animation.OvershootInterpolator(2.5f)).start()
            }
            false
        }
    }

    /** Screen entrance: fade and rise, with an optional delay for a staggered feel. */
    fun enter(v: android.view.View, delayMs: Long) {
        v.alpha = 0f; v.translationY = 18 * v.resources.displayMetrics.density
        v.animate().alpha(1f).translationY(0f).setStartDelay(delayMs).setDuration(320)
            .setInterpolator(android.view.animation.DecelerateInterpolator(2f)).start()
    }

    fun screenBackground() = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(BG_TOP, BG_BOTTOM))

    fun card(c: Context) = LinearLayout(c).apply {
        orientation = LinearLayout.VERTICAL
        background = box(c, CARD, CARD_STROKE)
        val p = dp(c, 16f).toInt()
        setPadding(p, p, p, p)
    }

    fun text(c: Context, t: String, sizeSp: Float = 15f, color: Int = Color.WHITE, bold: Boolean = false) = TextView(c).apply {
        text = t
        textSize = sizeSp
        setTextColor(color)
        if (bold) typeface = Typeface.DEFAULT_BOLD
    }

    /** Flat square button. primary = filled accent, otherwise outlined. */
    fun pill(c: Context, t: String, primary: Boolean = false, onClick: () -> Unit) = TextView(c).apply {
        text = t
        textSize = 15f
        typeface = Typeface.DEFAULT_BOLD
        gravity = Gravity.CENTER
        setTextColor(Color.WHITE)
        val h = dp(c, 12f).toInt()
        setPadding(h * 2, h, h * 2, h)
        val normal = if (primary) box(c, TEAL_DARK)
                     else box(c, RAISED, CARD_STROKE)
        val pressed = box(c, if (primary) TEAL else Color.rgb(40, 47, 59))
        background = StateListDrawable().apply {
            addState(intArrayOf(android.R.attr.state_pressed), pressed)
            addState(intArrayOf(), normal)
        }
        isClickable = true
        setOnClickListener { onClick() }
        pressable(this)
    }

    fun lp(w: Int = LinearLayout.LayoutParams.MATCH_PARENT, h: Int = LinearLayout.LayoutParams.WRAP_CONTENT,
           weight: Float = 0f, topDp: Float = 0f, c: Context? = null) =
        LinearLayout.LayoutParams(w, h, weight).apply { if (c != null) topMargin = dp(c, topDp).toInt() }
}

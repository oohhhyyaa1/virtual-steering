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
    val BG_TOP = Color.rgb(13, 18, 28)          // #0D121C
    val BG_BOTTOM = Color.rgb(7, 10, 16)        // #070A10
    val CARD = Color.rgb(17, 25, 37)            // #111925
    val RAISED = Color.rgb(23, 34, 49)          // #172231
    val CARD_STROKE = Color.argb(140, 60, 84, 115)
    val ACCENT = Color.rgb(0, 213, 255)         // #00D5FF cyan
    val ACCENT_DARK = Color.rgb(36, 168, 255)   // #24A8FF electric blue
    val GAS = Color.rgb(124, 255, 107)          // #7CFF6B
    val BRAKE = Color.rgb(255, 65, 75)          // #FF414B
    val TEXT = Color.rgb(242, 246, 252)         // #F2F6FC
    val TEXT_DIM = Color.rgb(130, 144, 164)     // #8290A4
    val WARN = Color.rgb(255, 170, 54)          // #FFAA36

    fun dp(c: Context, v: Float) = (v * c.resources.displayMetrics.density)

    fun rounded(c: Context, fill: Int, stroke: Int = 0, radiusDp: Float = 16f, strokeDp: Float = 1f) =
        GradientDrawable().apply {
            cornerRadius = dp(c, radiusDp)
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
        background = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(Color.rgb(21, 31, 46), CARD)).apply {
            cornerRadius = dp(c, 10f); setStroke(dp(c, 1f).toInt(), CARD_STROKE)
        }
        val p = dp(c, 16f).toInt()
        setPadding(p, p, p, p)
    }

    fun text(c: Context, t: String, sizeSp: Float = 15f, color: Int = Color.WHITE, bold: Boolean = false) = TextView(c).apply {
        text = t
        textSize = sizeSp
        setTextColor(color)
        if (bold) typeface = Typeface.DEFAULT_BOLD
    }

    /** Flat rounded button. primary = filled accent, otherwise outlined. */
    fun pill(c: Context, t: String, primary: Boolean = false, onClick: () -> Unit) = TextView(c).apply {
        text = t
        textSize = 15f
        typeface = Typeface.DEFAULT_BOLD
        gravity = Gravity.CENTER
        setTextColor(Color.WHITE)
        val h = dp(c, 12f).toInt()
        setPadding(h * 2, h, h * 2, h)
        val normal = if (primary) GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT, intArrayOf(ACCENT_DARK, Color.rgb(0, 190, 240)))
                         .apply { cornerRadius = dp(c, 6f) }
                     else rounded(c, RAISED, CARD_STROKE, 6f, 1.2f)
        val pressed = rounded(c, ACCENT, 0, 6f)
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

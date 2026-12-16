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
    // Night-drive dashboard palette: dusk purple sky, deep navy panels, cyan / violet glow.
    val BG_TOP = Color.rgb(46, 36, 92)
    val BG_BOTTOM = Color.rgb(6, 9, 30)
    val CARD = Color.rgb(18, 26, 70)
    val CARD_STROKE = Color.argb(110, 143, 140, 255)
    val ACCENT = Color.rgb(62, 230, 255)
    val ACCENT_DARK = Color.rgb(124, 92, 255)
    val GAS = Color.rgb(46, 242, 200)
    val BRAKE = Color.rgb(255, 80, 200)
    val TEXT_DIM = Color.argb(190, 190, 198, 240)
    val WARN = Color.rgb(255, 200, 90)

    fun dp(c: Context, v: Float) = (v * c.resources.displayMetrics.density)

    fun rounded(c: Context, fill: Int, stroke: Int = 0, radiusDp: Float = 16f, strokeDp: Float = 1f) =
        GradientDrawable().apply {
            cornerRadius = dp(c, radiusDp)
            setColor(fill)
            if (stroke != 0) setStroke(dp(c, strokeDp).toInt(), stroke)
        }

    fun screenBackground() = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(BG_TOP, Color.rgb(20, 24, 72), BG_BOTTOM))

    fun card(c: Context) = LinearLayout(c).apply {
        orientation = LinearLayout.VERTICAL
        background = rounded(c, CARD, CARD_STROKE)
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
        val normal = if (primary) GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT, intArrayOf(Color.rgb(40, 170, 230), ACCENT_DARK)).apply { cornerRadius = dp(c, 24f) }
                     else rounded(c, Color.argb(40, 18, 26, 70), CARD_STROKE, 24f, 1.5f)
        val pressed = GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT, intArrayOf(ACCENT, Color.rgb(160, 120, 255))).apply { cornerRadius = dp(c, 24f) }
        background = StateListDrawable().apply {
            addState(intArrayOf(android.R.attr.state_pressed), pressed)
            addState(intArrayOf(), normal)
        }
        isClickable = true
        setOnClickListener { onClick() }
    }

    fun lp(w: Int = LinearLayout.LayoutParams.MATCH_PARENT, h: Int = LinearLayout.LayoutParams.WRAP_CONTENT,
           weight: Float = 0f, topDp: Float = 0f, c: Context? = null) =
        LinearLayout.LayoutParams(w, h, weight).apply { if (c != null) topMargin = dp(c, topDp).toInt() }
}

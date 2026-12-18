package com.virtualsteering

import android.app.Activity
import android.app.Dialog
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout

/**
 * First-run guide: three illustrated steps on one screen. Shown once on first launch and again from
 * "How to connect" on the connect screen.
 */
object Welcome {

    fun shouldShow(a: Activity) = !a.getSharedPreferences("vs", Context.MODE_PRIVATE).getBoolean("welcomeSeen", false)

    fun open(a: Activity) {
        a.getSharedPreferences("vs", Context.MODE_PRIVATE).edit().putBoolean("welcomeSeen", true).apply()
        val d = Dialog(a, android.R.style.Theme_Black_NoTitleBar_Fullscreen)
        val pad = Ui.dp(a, 20f).toInt()
        val root = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            background = Ui.screenBackground()
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(pad * 2, pad, pad * 2, pad)
        }
        root.addView(Ui.text(a, "Welcome to Virtual Steering", 24f, bold = true).apply { gravity = Gravity.CENTER })
        root.addView(Ui.text(a, "Turn your phone into a steering wheel, flight yoke or shooter controller in three steps.", 14f, Ui.TEXT_DIM).apply {
            gravity = Gravity.CENTER; setPadding(0, Ui.dp(a, 4f).toInt(), 0, Ui.dp(a, 16f).toInt())
        })
        val steps = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL }
        fun step(n: Int, icon: String, title: String, body: String) = Ui.card(a).apply {
            gravity = Gravity.CENTER_HORIZONTAL
            val head = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER }
            head.addView(StepNumber(a, n), LinearLayout.LayoutParams(Ui.dp(a, 30f).toInt(), Ui.dp(a, 30f).toInt()))
            head.addView(IconView(a, icon), LinearLayout.LayoutParams(Ui.dp(a, 44f).toInt(), Ui.dp(a, 44f).toInt()).apply { leftMargin = Ui.dp(a, 12f).toInt() })
            addView(head)
            addView(Ui.text(a, title, 17f, bold = true).apply { gravity = Gravity.CENTER; setPadding(0, Ui.dp(a, 10f).toInt(), 0, Ui.dp(a, 4f).toInt()) })
            addView(Ui.text(a, body, 13f, Ui.TEXT_DIM).apply { gravity = Gravity.CENTER })
        }
        val gap = Ui.dp(a, 12f).toInt()
        steps.addView(step(1, "usb", "Start the PC app",
            "Your computer needs a small free program too (Windows or Linux). Get it, run it and leave it open.").apply {
                addView(Ui.pill(a, "Get the PC app") { GetPcApp.open(a) }.apply { textSize = 13f }, LinearLayout.LayoutParams(-1, -2).apply { topMargin = Ui.dp(a, 10f).toInt() })
            },
            LinearLayout.LayoutParams(0, -1, 1f))
        steps.addView(step(2, "wifi", "Connect",
            "Easiest: same Wi-Fi as the PC, tap \"Find my PC\". USB and Bluetooth work too."),
            LinearLayout.LayoutParams(0, -1, 1f).apply { leftMargin = gap })
        steps.addView(step(3, "car", "Hold it and play",
            "Hold the phone like a wheel, tap CENTER, then start any game that supports an Xbox controller."),
            LinearLayout.LayoutParams(0, -1, 1f).apply { leftMargin = gap })
        root.addView(steps, LinearLayout.LayoutParams(-1, 0, 1f))
        root.addView(Ui.pill(a, "Let's go", primary = true) { d.dismiss() },
            LinearLayout.LayoutParams(Ui.dp(a, 220f).toInt(), -2).apply { topMargin = Ui.dp(a, 16f).toInt() })
        d.window?.setWindowAnimations(android.R.style.Animation_Dialog)
        d.setContentView(root)
        d.show()
        Ui.enter(steps, 120)
    }

    /** Accent circle with a number, drawn so it looks the same on every phone. */
    private class StepNumber(c: Context, val n: Int) : View(c) {
        private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.ACCENT }
        private val txt = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Ui.BG_TOP; typeface = Typeface.DEFAULT_BOLD; textAlign = Paint.Align.CENTER
        }
        override fun onDraw(cv: Canvas) {
            val r = minOf(width, height) / 2f
            cv.drawCircle(width / 2f, height / 2f, r, fill)
            txt.textSize = r * 1.1f
            cv.drawText(n.toString(), width / 2f, height / 2f - (txt.ascent() + txt.descent()) / 2, txt)
        }
    }
}

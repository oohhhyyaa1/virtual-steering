package com.virtualsteering

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.view.View

/**
 * Line icons drawn with Canvas, so they look identical on every phone (emoji differ per vendor and Android version).
 * Drawn on a 24x24 grid and scaled to the view.
 */
@SuppressLint("ViewConstructor")
class IconView(context: Context, private val name: String, var color: Int = Ui.ACCENT) : View(context) {
    private val p = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND
    }
    private val path = Path()
    private val r = RectF()

    override fun onDraw(c: Canvas) {
        val s = minOf(width, height) / 24f
        c.save()
        c.translate((width - 24 * s) / 2f, (height - 24 * s) / 2f)
        c.scale(s, s)
        p.color = color
        p.strokeWidth = 1.8f
        p.style = Paint.Style.STROKE
        drawIcon(c)
        c.restore()
    }

    private fun fill() { p.style = Paint.Style.FILL }

    private fun drawIcon(c: Canvas) {
        when (name) {
            "car" -> {                         // steering wheel
                c.drawCircle(12f, 12f, 9f, p)
                c.drawCircle(12f, 12f, 2.6f, p)
                c.drawLine(3.4f, 10.5f, 9.5f, 11.4f, p)
                c.drawLine(20.6f, 10.5f, 14.5f, 11.4f, p)
                c.drawLine(12f, 14.6f, 12f, 21f, p)
            }
            "shooter" -> {                     // crosshair
                c.drawCircle(12f, 12f, 7.5f, p)
                c.drawLine(12f, 2f, 12f, 7f, p); c.drawLine(12f, 17f, 12f, 22f, p)
                c.drawLine(2f, 12f, 7f, 12f, p); c.drawLine(17f, 12f, 22f, 12f, p)
                fill(); c.drawCircle(12f, 12f, 1.6f, p)
            }
            "plane" -> {                       // yoke
                path.reset()
                path.moveTo(4f, 6f); path.lineTo(4f, 12f); path.quadTo(4f, 14f, 6f, 14f); path.lineTo(18f, 14f)
                path.quadTo(20f, 14f, 20f, 12f); path.lineTo(20f, 6f)
                c.drawPath(path, p)
                r.set(9f, 10f, 15f, 15.5f); c.drawRoundRect(r, 1.5f, 1.5f, p)
                c.drawLine(12f, 15.5f, 12f, 21f, p)
            }
            "phone" -> {                       // phone tilted
                c.save(); c.rotate(-18f, 12f, 12f)
                r.set(7f, 3f, 17f, 21f); c.drawRoundRect(r, 2.5f, 2.5f, p)
                c.drawLine(10.5f, 18f, 13.5f, 18f, p)
                c.restore()
                path.reset(); path.addArc(RectF(1f, 4f, 23f, 26f), 200f, 40f); c.drawPath(path, p)
            }
            "touch" -> {                       // finger on a ring
                c.drawCircle(12f, 9f, 6.5f, p)
                path.reset()
                path.moveTo(12f, 9f); path.lineTo(12f, 17f)
                path.moveTo(12f, 13f); path.quadTo(15f, 12.5f, 16f, 14.5f); path.lineTo(16f, 18f)
                path.quadTo(16f, 22f, 12.5f, 22f); path.lineTo(11f, 22f); path.quadTo(8.5f, 22f, 7.5f, 19.5f); path.lineTo(6.5f, 16.5f)
                c.drawPath(path, p)
            }
            "usb" -> {                         // plug
                r.set(8f, 9f, 16f, 17f); c.drawRoundRect(r, 1.5f, 1.5f, p)
                c.drawLine(10.5f, 9f, 10.5f, 5f, p); c.drawLine(13.5f, 9f, 13.5f, 5f, p)
                c.drawLine(12f, 17f, 12f, 21.5f, p)
            }
            "star" -> {
                path.reset()
                for (i in 0 until 10) {
                    val a = Math.toRadians(-90.0 + i * 36); val rad = if (i % 2 == 0) 9.5 else 4.2
                    val x = (12 + rad * Math.cos(a)).toFloat(); val y = (12.6 + rad * Math.sin(a)).toFloat()
                    if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
                }
                path.close(); c.drawPath(path, p)
            }
            "update" -> {
                c.drawLine(12f, 4f, 12f, 14.5f, p)
                c.drawLine(7.5f, 10.5f, 12f, 15f, p); c.drawLine(16.5f, 10.5f, 12f, 15f, p)
                c.drawLine(5f, 19.5f, 19f, 19.5f, p)
            }
            "wifi" -> {
                for ((i, rad) in floatArrayOf(4f, 8f, 12f).withIndex()) {
                    r.set(12f - rad, 19f - rad, 12f + rad, 19f + rad)
                    c.drawArc(r, 225f, 90f, false, p)
                    if (i == 0) { fill(); c.drawCircle(12f, 19f, 1.3f, p); p.style = Paint.Style.STROKE }
                }
            }
            "bluetooth" -> {
                path.reset()
                path.moveTo(7f, 7.5f); path.lineTo(17f, 16f); path.lineTo(12f, 20.5f); path.lineTo(12f, 3.5f)
                path.lineTo(17f, 8f); path.lineTo(7f, 16.5f)
                c.drawPath(path, p)
            }
            "reconnect" -> {
                r.set(5f, 5f, 19f, 19f)
                c.drawArc(r, 40f, 300f, false, p)
                path.reset(); path.moveTo(19.5f, 4.5f); path.lineTo(18.6f, 9.2f); path.lineTo(14f, 8.2f); c.drawPath(path, p)
            }
            "gauge" -> {                       // dashboard
                r.set(3f, 5f, 21f, 23f)
                c.drawArc(r, 160f, 220f, false, p)
                c.drawLine(12f, 14f, 16.5f, 9.5f, p)
                fill(); c.drawCircle(12f, 14f, 1.5f, p)
            }
        }
    }
}

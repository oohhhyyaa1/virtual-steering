package com.virtualsteering

import android.app.Activity
import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.view.Gravity
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Toast

/** For people who only have the phone app: what else they need, and ways to get the link over to the computer. */
object GetPcApp {
    private const val SHOWN = "github.com/oohhhyyaa1/virtual-steering/releases"
    private const val URL = "https://$SHOWN/latest"

    fun open(a: Activity) {
        val dp = { v: Float -> Ui.dp(a, v).toInt() }
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(22f), dp(8f), dp(22f), dp(8f)) }
        fun text(t: String, dim: Boolean = false, size: Float = 14f, top: Float = 8f) =
            col.addView(Ui.text(a, t, size, if (dim) Ui.TEXT_DIM else Ui.TEXT).apply { setPadding(0, dp(top), 0, 0) })

        text("This phone app is the controller. A small free program on your computer passes it on to your games.", dim = true, top = 0f)
        text("On your computer, open this page in the browser:", top = 12f)
        col.addView(Ui.text(a, SHOWN, 17f, Ui.ACCENT, bold = true).apply { setPadding(0, dp(4f), 0, dp(4f)); setTextIsSelectable(true) })
        val row = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; setPadding(0, dp(8f), 0, dp(4f)) }
        fun button(t: String, primary: Boolean, f: () -> Unit) =
            row.addView(Ui.pill(a, t, primary, f), LinearLayout.LayoutParams(0, -2, 1f).apply { rightMargin = dp(8f) })
        button("Send me the link", true) {
            // Any app that can reach the computer: email, a chat with yourself, Quick Share, a notes app...
            val send = Intent(Intent.ACTION_SEND).setType("text/plain")
                .putExtra(Intent.EXTRA_SUBJECT, "Virtual Steering for the PC")
                .putExtra(Intent.EXTRA_TEXT, "Virtual Steering, PC app (Windows and Linux): $URL")
            try { a.startActivity(Intent.createChooser(send, "Send the link to your computer")) }
            catch (_: Exception) { copy(a) }
        }
        button("Copy link", false) { copy(a) }
        col.addView(row)

        text("Windows", size = 15f, top = 14f)
        text("1.  Download VirtualSteering-PC.zip, right-click it and choose Extract All.\n" +
             "2.  Install the free ViGEmBus driver. The app has a button for it under Get started.\n" +
             "3.  Run VirtualSteering.exe and leave it open.", dim = true, size = 13f, top = 4f)
        text("Linux", size = 15f, top = 12f)
        text("Download VirtualSteering-Linux-x64.tar.gz, unpack it and follow README.txt inside.", dim = true, size = 13f, top = 4f)
        text("Then, on the same Wi-Fi, tap Find my PC here. There is no Mac version.", size = 13f, top = 12f)

        AlertDialog.Builder(a).setTitle("Get the PC app").setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Done", null).show()
    }

    private fun copy(a: Activity) {
        (a.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("Virtual Steering", URL))
        Toast.makeText(a, "Link copied. Paste it in a message or email to yourself.", Toast.LENGTH_LONG).show()
    }
}

package com.virtualsteering

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothManager
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast

class MainActivity : Activity() {
    private lateinit var settings: Settings
    private lateinit var tilt: Tilt
    private val state = ControlState()
    private val ui = Handler(Looper.getMainLooper())
    private val feedback by lazy { Feedback(this, settings) }

    @Volatile private var link: Link? = null
    private var control: ControlView? = null
    @Volatile private var sending = false
    private var sender: Thread? = null
    private var voice: VoiceEngineerRunner? = null
    private var head: HeadTracker? = null
    @Volatile private var v2: V2Session? = null
    @Volatile private var dashboard: android.view.View? = null
    private var dashboardId = DashboardRepository.FACTORY_ID
    private var firstStart = false
    private var attemptToken = 0   // bumped by every new connect attempt; stale auto-retries check it and stop

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        settings = Settings(this)
        Ui.amoled = settings.amoled
        tilt = Tilt(this)
        state.mode = settings.mode
        firstStart = Welcome.shouldShow(this)
        showConnect("")
        if (firstStart) Welcome.open(this)
        Updates.check(settings) { ui.post { if (control == null && !isFinishing) showConnect(status.text.toString()) } }
        // Plug and play: with a previous connection and "Connect automatically" on (the default), open straight into the controller when the PC
        // is there. If it is not (PC app not started, cable out) the menu stays and says so; the first start after installing always shows the menu.
        if (!firstStart && settings.autoReconnect && settings.lastLink.isNotEmpty()) ui.postDelayed({ if (control == null && !isFinishing) reconnect(tries = 2) }, 500)
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
        if (control != null) startControl()
    }

    override fun onPause() {
        super.onPause()
        (dashboard as? CustomDashboardView)?.let { if (it.editing) it.finishEditing() }   // never lose an edit when the app goes away
        stopControl()  // PC failsafe centers everything while we're in the background
    }

    override fun onDestroy() {
        super.onDestroy()
        attemptToken++
        stopControl()
        Thread { link?.close() }.start()
    }

    /** While head tracking runs, volume down means "straight ahead": look at the screen and press it. */
    override fun onKeyDown(keyCode: Int, event: android.view.KeyEvent?): Boolean {
        if (keyCode == android.view.KeyEvent.KEYCODE_VOLUME_DOWN && HeadTracker.active != null) { HeadTracker.active?.recenter(); return true }
        return super.onKeyDown(keyCode, event)
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if ((dashboard as? CustomDashboardView)?.editing == true) (dashboard as CustomDashboardView).finishEditing()
        else if (dashboard != null) closeDashboard()
        else if (control != null) disconnect("", retry = false) else super.onBackPressed()
    }

    // ---------------- connect screen ----------------
    private lateinit var status: TextView
    private lateinit var wifiResults: LinearLayout
    private lateinit var btResults: LinearLayout
    private val modeCards = HashMap<Int, LinearLayout>()
    private lateinit var tiltCard: LinearLayout
    private lateinit var touchCard: LinearLayout
    private lateinit var touchCardTitle: TextView
    private lateinit var steerHeader: View
    private var presetPill: TextView? = null
    private lateinit var steerRow: View

    private fun dp(v: Float) = Ui.dp(this, v)

    private fun showConnect(message: String) {
        control = null
        val pad = dp(20f).toInt()
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            background = Ui.screenBackground()
            setPadding(pad * 2, pad, pad * 2, pad)
        }
        val left = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val right = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(pad, 0, 0, 0) }
        root.addView(ScrollView(this).apply { addView(left); isVerticalScrollBarEnabled = false }, LinearLayout.LayoutParams(0, -1, 0.95f))
        root.addView(ScrollView(this).apply { addView(right); isVerticalScrollBarEnabled = false }, LinearLayout.LayoutParams(0, -1, 1.05f))

        // ----- left: title, mode, steering, reconnect -----
        left.addView(Ui.text(this, if (firstStart) "Welcome" else "Welcome back", 13f, Ui.TEXT_DIM))
        left.addView(Ui.text(this, "Let's drive", 30f, bold = true))
        left.addView(Ui.text(this, "VIRTUAL STEERING 1.3.8", 11f, Ui.TEAL, bold = true).apply { letterSpacing = 0.18f; setPadding(0, dp(2f).toInt(), 0, 0) })

        left.addView(section("MODE"))
        val modes = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        modeCards.clear()
        modeCards[Protocol.MODE_CAR] = choiceCard("car", "Car", "Wheel · pedals") { setMode(Protocol.MODE_CAR) }
        modeCards[Protocol.MODE_PLANE] = choiceCard("plane", "Plane", "Yoke · throttle") { setMode(Protocol.MODE_PLANE) }
        modeCards[Protocol.MODE_SHOOTER] = choiceCard("shooter", "Shooter", "Move · aim · fire") { setMode(Protocol.MODE_SHOOTER) }
        modes.addView(modeCards[Protocol.MODE_CAR], LinearLayout.LayoutParams(0, -2, 1f).apply { rightMargin = dp(4f).toInt() })
        modes.addView(modeCards[Protocol.MODE_PLANE], LinearLayout.LayoutParams(0, -2, 1f).apply { leftMargin = dp(4f).toInt(); rightMargin = dp(4f).toInt() })
        modes.addView(modeCards[Protocol.MODE_SHOOTER], LinearLayout.LayoutParams(0, -2, 1f).apply { leftMargin = dp(4f).toInt() })
        left.addView(modes)

        steerHeader = section("STEERING")
        left.addView(steerHeader)
        val steer = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        tiltCard = choiceCard("phone", "Tilt phone", "Gyro: turn the phone") { settings.touchSteering = false; refreshChoices() }
        touchCard = choiceCard("touch", "Touch wheel", "Steer with your finger") { settings.touchSteering = true; refreshChoices() }
        touchCardTitle = touchCard.getChildAt(1) as TextView
        steer.addView(tiltCard, LinearLayout.LayoutParams(0, -2, 1f).apply { rightMargin = dp(6f).toInt() })
        steer.addView(touchCard, LinearLayout.LayoutParams(0, -2, 1f).apply { leftMargin = dp(6f).toInt() })
        left.addView(steer)
        steerRow = steer
        refreshChoices()

        left.addView(section("PRESETS"))
        presetPill = Ui.pill(this, "") { openPresets() }
        left.addView(presetPill)
        refreshChoices()

        fun look() = left.addView(CheckBox(this).apply {
            text = "AMOLED mode: pure black, saves battery"
            setTextColor(Ui.TEXT_DIM)
            isChecked = settings.amoled
            setOnCheckedChangeListener { _, c -> settings.amoled = c; Ui.amoled = c; showConnect("") }
        })
        if (settings.lastLink.isNotEmpty()) {
            left.addView(section("LAST CONNECTION"))
            left.addView(Ui.pill(this, "Reconnect · ${settings.lastLinkName.ifEmpty { if (settings.lastLink == "usb") "USB cable" else settings.lastLink }}", primary = true) { reconnect(tries = 1) })
            left.addView(CheckBox(this).apply {
                text = "Connect by itself when the app opens, and reconnect if the link drops"
                setTextColor(Ui.TEXT_DIM)
                isChecked = settings.autoReconnect
                setOnCheckedChangeListener { _, c -> settings.autoReconnect = c }
            })
        }
        left.addView(section("DISPLAY"))
        look()
        left.addView(section("UPDATES"))
        left.addView(CheckBox(this).apply {
            text = "Tell me about new versions (asks GitHub once a day)"
            setTextColor(Ui.TEXT_DIM)
            isChecked = settings.checkUpdates
            setOnCheckedChangeListener { _, c -> settings.checkUpdates = c; if (c) Updates.check(settings) { ui.post { if (control == null) showConnect("") } } }
        })

        // ----- right: status + connection cards -----
        status = Ui.text(this, message, 14f, Ui.WARN, bold = true).apply { setPadding(0, 0, 0, dp(8f).toInt()) }
        right.addView(status)
        // At most one note: a new version first, otherwise the friendly ask for a star (not on the very first start).
        val update = Updates.available(settings)
        if (update != null) right.addView(note("update", "Version $update is out.", "Get it", "Later", { openWeb(Updates.RELEASE_PAGE) }) { Updates.later = true }, noteLp())
        else if (!settings.starNoteDone && !firstStart) right.addView(
            note("star", "Enjoying it? A star on GitHub would be great.", "Star", "No thanks", { openWeb(Updates.REPO) }) { settings.starNoteDone = true }, noteLp())

        // Nobody has connected from this phone yet: they may not know there is a PC app at all.
        if (settings.lastLink.isEmpty()) right.addView(connCard("phone", "Step 1: the PC app", "Your games run on the computer, so it needs a small free program too.").apply {
            addView(Ui.pill(this@MainActivity, "Get the PC app", primary = true) { GetPcApp.open(this@MainActivity) }, Ui.lp(topDp = 10f, c = this@MainActivity))
        }, Ui.lp().apply { bottomMargin = dp(12f).toInt() })

        right.addView(connCard("wifi", "Wi-Fi  ·  easiest", "Phone and PC on the same Wi-Fi. Finds your PC by itself.").apply {
            addView(Ui.pill(this@MainActivity, "Find my PC", primary = true) { searchWifi() }, Ui.lp(topDp = 10f, c = this@MainActivity))
            wifiResults = LinearLayout(this@MainActivity).apply { orientation = LinearLayout.VERTICAL }
            addView(wifiResults)
            val row = LinearLayout(this@MainActivity).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
            val ip = EditText(this@MainActivity).apply {
                hint = "or type the PC's IP"
                setTextColor(Color.WHITE); setHintTextColor(Color.GRAY); isSingleLine = true
                if (settings.lastLink.startsWith("wifi:")) setText(settings.lastLink.removePrefix("wifi:"))
            }
            row.addView(ip, LinearLayout.LayoutParams(0, -2, 1f))
            row.addView(Ui.pill(this@MainActivity, "Connect") {
                val t = ip.text.toString().trim()
                if (t.isNotEmpty()) connect(UdpLink(t), "wifi:$t", "Wi-Fi ($t)")
            })
            addView(row, Ui.lp(topDp = 6f, c = this@MainActivity))
        }, Ui.lp())

        right.addView(connCard("usb", "USB cable", "Most stable, lowest lag. Needs USB debugging (see How to connect).").apply {
            addView(Ui.pill(this@MainActivity, "Connect", primary = true) { connect(UsbLink(), "usb", "USB cable") }, Ui.lp(topDp = 10f, c = this@MainActivity))
        }, Ui.lp(topDp = 12f, c = this))

        right.addView(connCard("bluetooth", "Bluetooth", "Pair the phone with the PC once in its Bluetooth settings.").apply {
            addView(Ui.pill(this@MainActivity, "Show paired PCs", primary = true) { showBluetooth() }, Ui.lp(topDp = 10f, c = this@MainActivity))
            btResults = LinearLayout(this@MainActivity).apply { orientation = LinearLayout.VERTICAL }
            addView(btResults)
        }, Ui.lp(topDp = 12f, c = this))

        right.addView(Ui.text(this,
            "Start VirtualSteering.exe on the PC first. In game, hold the phone in your neutral position and tap CENTER.",
            12f, Ui.TEXT_DIM).apply { setPadding(0, dp(12f).toInt(), 0, 0) })
        right.addView(Ui.pill(this, "Get the PC app") { GetPcApp.open(this) }, Ui.lp(topDp = 10f, c = this))
        right.addView(Ui.pill(this, "How to connect") { Welcome.open(this) }, Ui.lp(topDp = 8f, c = this))
        right.addView(Ui.text(this,
            "USB debugging: Settings > About phone > Software information, tap Build number 7 times, then Settings > Developer options > USB debugging.",
            12f, Ui.TEXT_DIM).apply { setPadding(0, dp(8f).toInt(), 0, 0) })

        // Keep focus on the root so no checkbox / text field grabs it and scrolls a column away from the top.
        root.isFocusableInTouchMode = true
        root.descendantFocusability = android.view.ViewGroup.FOCUS_BEFORE_DESCENDANTS
        setContentView(root)
        root.requestFocus()
        Ui.enter(left, 0); Ui.enter(right, 70)
        hideSystemBars()
    }

    private fun noteLp() = Ui.lp().apply { bottomMargin = dp(12f).toInt() }

    /** One line on the menu with two buttons, never a pop-up. Both hide it; [done] remembers that. */
    private fun note(icon: String, text: String, yes: String, no: String, open: () -> Unit, done: () -> Unit) = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        background = Ui.box(this@MainActivity, Ui.CARD, Ui.CARD_STROKE)
        val p = dp(8f).toInt()
        setPadding(p * 2, p, p, p)
        fun button(t: String, color: Int, f: () -> Unit) = Ui.pill(this@MainActivity, t) { f(); done(); visibility = View.GONE }
            .apply { textSize = 13f; setTextColor(color); setPadding(p * 2, p, p * 2, p) }
        addView(IconView(this@MainActivity, icon), LinearLayout.LayoutParams(dp(22f).toInt(), dp(22f).toInt()).apply { rightMargin = p })
        addView(Ui.text(this@MainActivity, text, 13f), LinearLayout.LayoutParams(0, -2, 1f))
        addView(button(yes, Ui.TEAL, open), LinearLayout.LayoutParams(-2, -2).apply { leftMargin = p; rightMargin = p })
        addView(button(no, Ui.TEXT_DIM) {})
    }

    private fun openWeb(url: String) = try {
        startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(url)))
    } catch (_: Exception) { Toast.makeText(this, url, Toast.LENGTH_LONG).show() }

    private fun section(t: String) = Ui.text(this, t, 12f, Ui.TEXT_DIM, bold = true).apply {
        letterSpacing = 0.15f
        setPadding(0, dp(18f).toInt(), 0, dp(8f).toInt())
    }

    /** Big selectable card: drawn icon, title, one-line description. */
    private fun choiceCard(icon: String, title: String, desc: String, onClick: () -> Unit) = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        gravity = Gravity.CENTER
        val p = dp(12f).toInt()
        setPadding(p, p, p, p)
        addView(IconView(this@MainActivity, icon), LinearLayout.LayoutParams(dp(40f).toInt(), dp(40f).toInt()).apply { bottomMargin = dp(4f).toInt() })
        addView(Ui.text(this@MainActivity, title, 17f, bold = true).apply { gravity = Gravity.CENTER })
        addView(Ui.text(this@MainActivity, desc, 12f, Ui.TEXT_DIM).apply { gravity = Gravity.CENTER })
        isClickable = true
        setOnClickListener { onClick() }
        Ui.pressable(this)
    }

    private fun styleChoice(v: LinearLayout, selected: Boolean) {
        v.background = if (selected) Ui.box(this, Ui.SELECTED_FILL, Ui.TEAL, 1.5f)
                       else Ui.box(this, Ui.CARD, Ui.CARD_STROKE)
    }

    private fun setMode(m: Int) {
        settings.mode = m
        state.mode = m
        refreshChoices()
    }

    /** Mode and steering type are saved per mode, so redraw both pickers. */
    private fun refreshChoices() {
        for ((m, v) in modeCards) styleChoice(v, m == settings.mode)
        touchCardTitle.text = if (settings.mode == Protocol.MODE_PLANE) "Touch stick" else "Touch wheel"
        // Shooter mode aims by swiping, so the tilt/touch choice doesn't apply.
        val vis = if (settings.mode == Protocol.MODE_SHOOTER) View.GONE else View.VISIBLE
        steerHeader.visibility = vis; steerRow.visibility = vis
        // The presets button follows the mode: its games and its active preset.
        presetPill?.text = settings.activePreset.ifEmpty {
            when (settings.mode) { Protocol.MODE_PLANE -> "Flying game presets"; Protocol.MODE_SHOOTER -> "Shooting game presets"; else -> "Driving game presets" }
        }.let { if (settings.activePreset.isEmpty()) it else "Preset: $it" }
        styleChoice(tiltCard, !settings.touchSteering)
        styleChoice(touchCard, settings.touchSteering)
    }

    private fun connCard(icon: String, title: String, subtitle: String) = Ui.card(this).apply {
        val head = LinearLayout(this@MainActivity).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        head.addView(IconView(this@MainActivity, icon), LinearLayout.LayoutParams(dp(30f).toInt(), dp(30f).toInt()).apply { rightMargin = dp(14f).toInt() })
        val texts = LinearLayout(this@MainActivity).apply { orientation = LinearLayout.VERTICAL }
        texts.addView(Ui.text(this@MainActivity, title, 17f, bold = true))
        texts.addView(Ui.text(this@MainActivity, subtitle, 12f, Ui.TEXT_DIM))
        head.addView(texts)
        addView(head)
    }

    private fun resultButton(t: String, onClick: () -> Unit) = Ui.pill(this, t, onClick = onClick).apply {
        layoutParams = Ui.lp(topDp = 8f, c = this@MainActivity)
    }

    private fun setStatus(t: String) = ui.post { if (control == null) status.text = t }

    private fun searchWifi() {
        status.text = "Searching the Wi-Fi network…"
        wifiResults.removeAllViews()
        Thread {
            val found = try { Discovery.search() } catch (e: Exception) { emptyList() }
            ui.post {
                if (control != null) return@post
                if (found.isEmpty()) {
                    status.text = "No PC found. Is VirtualSteering running on the PC, on the same Wi-Fi? You can also type its IP."
                    wifiResults.addView(resultButton("I don't have the PC app yet") { GetPcApp.open(this) })
                } else {
                    if (found.size == 1) { val (ip, name) = found[0]; connect(UdpLink(ip), "wifi:$ip", "Wi-Fi ($name)"); return@post }
                    status.text = "Tap your PC:"
                    for ((ip, name) in found) wifiResults.addView(resultButton("$name  ·  $ip") { connect(UdpLink(ip), "wifi:$ip", "Wi-Fi ($name)") })
                }
            }
        }.start()
    }

    private fun hasBtPermission() = Build.VERSION.SDK_INT < 31 ||
        checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

    @SuppressLint("MissingPermission")
    private fun showBluetooth() {
        if (!hasBtPermission()) {
            requestPermissions(arrayOf(Manifest.permission.BLUETOOTH_CONNECT), 1)
            return
        }
        val adapter = (getSystemService(BLUETOOTH_SERVICE) as BluetoothManager).adapter
        btResults.removeAllViews()
        if (adapter == null || !adapter.isEnabled) { status.text = "Turn Bluetooth on first."; return }
        val devices = adapter.bondedDevices.orEmpty()
        if (devices.isEmpty()) { status.text = "No paired devices. Pair this phone with your PC in Windows Bluetooth settings."; return }
        status.text = "Tap your PC:"
        for (d in devices) {
            val name = d.name ?: d.address
            btResults.addView(resultButton(name) { connect(BluetoothLink(d, name), "bt:${d.address}", "Bluetooth ($name)") })
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        if (requestCode == 1) {
            if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED) showBluetooth()
            else status.text = "Bluetooth permission is needed to talk to the PC over Bluetooth."
        }
    }

    // ---------------- connecting / reconnecting ----------------
    private fun connect(l: Link, key: String, name: String) {
        val token = ++attemptToken
        status.text = "Connecting via $name…"
        tryLink(l, key, name, token) { msg -> if (token == attemptToken) setStatus(msg) }
    }

    /** Runs connect() in the background; on success switches to the controls, otherwise calls onFail. */
    private fun tryLink(l: Link, key: String, name: String, token: Int, onFail: (String) -> Unit) {
        Thread {
            try {
                l.connect()
                ui.post {
                    if (token != attemptToken || control != null) { Thread { l.close() }.start(); return@post }
                    link = l
                    settings.lastLink = key
                    settings.lastLinkName = name
                    showControl()
                }
            } catch (e: Exception) {
                l.close()
                ui.post { onFail(e.message ?: "Could not connect.") }
            }
        }.start()
    }

    @SuppressLint("MissingPermission")
    private fun linkFor(key: String): Link? = when {
        key == "usb" -> UsbLink()
        key.startsWith("wifi:") -> UdpLink(key.removePrefix("wifi:"))
        key.startsWith("bt:") && hasBtPermission() -> {
            val adapter = (getSystemService(BLUETOOTH_SERVICE) as BluetoothManager).adapter
            if (adapter == null || !adapter.isEnabled) null
            else adapter.getRemoteDevice(key.removePrefix("bt:")).let { BluetoothLink(it, it.name ?: "PC") }
        }
        else -> null
    }

    /** Tries the last connection up to [tries] times, 2 s apart. Any manual connect cancels it. */
    private fun reconnect(tries: Int) {
        val key = settings.lastLink
        val name = settings.lastLinkName.ifEmpty { key }
        val token = ++attemptToken
        fun attempt(n: Int) {
            if (token != attemptToken || control != null) return
            val l = linkFor(key) ?: run { setStatus("Can't reconnect to $name right now. Pick a connection."); return }
            status.text = if (tries > 1) "Reconnecting to $name ($n/$tries)…" else "Reconnecting to $name…"
            tryLink(l, key, name, token) { msg ->
                if (token != attemptToken) return@tryLink
                if (n < tries) ui.postDelayed({ attempt(n + 1) }, 2000) else setStatus(msg)
            }
        }
        attempt(1)
    }

    // ---------------- controls / sending ----------------
    private fun showControl() {
        Presets.refreshOnce(settings)
        startFeedbackReader()
        val v = ControlView(this, state, tilt, settings,
            onSettings = { Dialogs.settings(this, settings, tilt) { hideSystemBars(); tilt.smoothing = settings.smoothing; control?.relayout() } },
            onExit = { disconnect("", retry = false) },
            onDash = { openDashboard() },
            onShot = { takeShot() },
            swapLabel = { Presets.swapLabel(settings) },
            onSwap = { swapPreset() },
            pcKeys = { v2?.keysFor(settings.mode) })
        v.status = status@{
            val ping = feedback.pingMs
            val quality = LinkQuality.label(ping, feedback.latency.percentiles()?.get(1))
            val pingText = if (ping >= 0) "  ·  ping ${ping.toInt()} ms${if (quality.isNotEmpty()) " ($quality)" else ""}" else ""
            val rumbleText = if (feedback.rumble > 0) "  ·  rumble ${feedback.rumble * 100 / 255}%" else ""
            val s2 = v2
            // A stream link can look alive while the PC app hangs: warn if nothing came back for 2 s.
            val silent = feedback.lastFrameAt != 0L && System.nanoTime() - feedback.lastFrameAt > 2_000_000_000L
            if (silent) return@status "${settings.lastLinkName}  ·  PC not responding"
            val profText = if (s2 != null && s2.negotiated) "  ·  ${s2.profileName}" else ""
            "${settings.lastLinkName}$pingText$rumbleText$profText"
        }
        v.speedMps = { v2?.liveTelemetry()?.takeIf { it.has(Telemetry.SPEED) }?.speedMps }
        control = v
        Dialogs.onEditLayout = { v.startEditing() }
        Dialogs.onOpenPresets = { openPresets() }
        setContentView(v)
        hideSystemBars()
        startControl()
        // An older PC app gets move, fire, buttons and aim left/right, but not aim up/down: say so once per session.
        if (settings.mode == Protocol.MODE_SHOOTER) ui.postDelayed({
            if (control === v && settings.mode == Protocol.MODE_SHOOTER && v2?.shooterAim() != true)
                Toast.makeText(this, "Your PC app is older: update it to aim up/down. Moving, fire, aim left/right and buttons work.", Toast.LENGTH_LONG).show()
        }, 7000)
        // Offered once, not at every start: a user who skips it keeps working with slide pedals ("slide up = more") and can calibrate later in Settings.
        if (settings.mode != Protocol.MODE_SHOOTER && settings.pedalPressure && !settings.pressureCalibrated && !settings.pressurePrompted) {
            settings.pressurePrompted = true
            ui.postDelayed({ if (control === v) Dialogs.calibratePressure(this, settings) { hideSystemBars() } }, 400)
        }
    }

    /** GTA 5, Watch Dogs, RDR2: switch between the game's two presets (car or horse, on foot) without leaving the controller screen. */
    private fun swapPreset() {
        val p = Presets.swap(settings) ?: return
        state.mode = settings.mode
        tilt.smoothing = settings.smoothing
        tilt.driftComp = settings.driftComp
        control?.relayout()
        Toast.makeText(this, p.name + when (Presets.swapLabel(settings)) { "ON FOOT" -> if (p.mode == Protocol.MODE_SHOOTER) "" else ": driving"; else -> ": on foot" }, Toast.LENGTH_SHORT).show()
    }

    /** Presets menu; after applying, reload everything a preset can change. */
    /** SHOT: the PC saves a screenshot and streams it here; it lands in the phone's Pictures too. */
    private fun takeShot() {
        val s = v2
        if (s == null || !s.requestShot()) {
            Toast.makeText(this, "Update the PC app to take screenshots", Toast.LENGTH_SHORT).show()
            return
        }
        s.onShot = { name, jpeg ->
            val saved = jpeg != null && saveToGallery(name.ifEmpty { "Screenshot.jpg" }, jpeg)
            ui.post {
                Toast.makeText(this, if (saved) "Screenshot saved on PC and phone (Pictures/Virtual Steering)"
                                     else "Screenshot failed. Is the PC app running?", Toast.LENGTH_SHORT).show()
            }
        }
        Toast.makeText(this, "Taking PC screenshot", Toast.LENGTH_SHORT).show()
    }

    private fun saveToGallery(name: String, jpeg: ByteArray): Boolean = try {
        if (Build.VERSION.SDK_INT >= 29) {
            val v = android.content.ContentValues().apply {
                put(android.provider.MediaStore.Images.Media.DISPLAY_NAME, name)
                put(android.provider.MediaStore.Images.Media.MIME_TYPE, "image/jpeg")
                put(android.provider.MediaStore.Images.Media.RELATIVE_PATH, "Pictures/Virtual Steering")
            }
            val uri = contentResolver.insert(android.provider.MediaStore.Images.Media.EXTERNAL_CONTENT_URI, v)!!
            contentResolver.openOutputStream(uri)!!.use { it.write(jpeg) }
        } else {   // Android 8-9: app's own Pictures folder, no permission needed
            val dir = java.io.File(getExternalFilesDir(android.os.Environment.DIRECTORY_PICTURES), "Virtual Steering").apply { mkdirs() }
            java.io.File(dir, name).writeBytes(jpeg)
        }
        true
    } catch (_: Exception) { false }

    private fun openPresets() = PresetsMenu.open(this, settings) {
        state.mode = settings.mode
        tilt.smoothing = settings.smoothing
        tilt.driftComp = settings.driftComp
        control?.relayout()
        if (control == null) refreshChoices()
        hideSystemBars()
    }

    /** Live game dashboard. The controls send neutral input while it is open, so a mounted phone can't steer by accident. */
    private fun openDashboard() = showDashboard(settings.dashboards.idFor(settings.profileId))

    /** The factory dashboard (DashboardView) or one of the user's own (CustomDashboardView). */
    private fun showDashboard(id: String) {
        val v = control ?: return
        (dashboard as? CustomDashboardView)?.let { if (it.editing) it.finishEditing() }
        val tel = { v2?.liveTelemetry() }
        val custom = if (id == DashboardRepository.FACTORY_ID) null else settings.dashboards.load(id)
        val d: android.view.View = if (custom != null) CustomDashboardView(this, custom, settings, tel, { v.status() }, { closeDashboard() }, { chooseDashboard() },
            { saved -> settings.dashboards.save(saved) }, { w, done -> DashboardDialogs.configure(this, w, done) }, { done -> DashboardDialogs.addWidget(this, settings, done) })
        else DashboardView(this, settings, tel, { v.status() }, onDrive = { closeDashboard() }, onChoose = { chooseDashboard() })
        dashboardId = if (custom != null) id else DashboardRepository.FACTORY_ID
        dashboard = d
        setContentView(d)
        hideSystemBars()
    }

    private fun chooseDashboard() {
        DashboardDialogs.choose(this, settings.dashboards, dashboardId, settings.profileId, onPick = { showDashboard(it) }, onChanged = {})
    }

    private fun closeDashboard() {
        (dashboard as? CustomDashboardView)?.let { if (it.editing) it.finishEditing() }
        dashboard = null
        control?.let { setContentView(it); it.relayout() }
        hideSystemBars()
    }

    /** One reader per link, alive as long as that link is current (survives pause/resume). */
    private fun startFeedbackReader() {
        val l = link ?: return
        // Fresh v2 session per link: HELLO, then profile + heartbeat if the PC speaks v2 (1.x PCs simply never answer).
        val session = V2Session(state, { feedback.pingMs }, settings.pairKey(), settings.pairShortCode.ifEmpty { null },
            { key -> settings.pairKeyHex = Pairing.toHex(key); settings.pairShortCode = "" }, { feedback.latency.percentiles() }) { id, _, mode ->
            ui.post {
                settings.profileId = id
                if (mode == Protocol.MODE_CAR || mode == Protocol.MODE_PLANE || mode == Protocol.MODE_SHOOTER) { settings.mode = mode; state.mode = mode }
                Presets.refreshOnce(settings)
                control?.relayout()
            }
        }
        v2 = session
        feedback.session = session
        // Head tracking for OpenTrack: its own sensor listener, sent from the sender thread; only when the user turned it on.
        head?.stop(); head = null
        val hc = settings.head().load()
        if (hc.enabled) HeadTracker(this, hc).let { t -> if (t.start()) { head = t; session.headSource = { t.sample() } } else runOnUiThread { android.widget.Toast.makeText(this, "Head tracking needs the rotation sensor, which this phone does not have", android.widget.Toast.LENGTH_LONG).show() } }
        Thread { feedback.run(l) { link === l } }.apply { name = "feedback"; isDaemon = true; start() }
    }

    private fun startControl() {
        if (sending) return
        val l = link ?: return
        tilt.smoothing = settings.smoothing
        tilt.driftComp = settings.driftComp
        tilt.start()
        HapticPlan.install(settings.haptics().load().overrides())   // the user's own vibration patterns, if any
        voice = VoiceEngineerRunner(this, settings) { v2?.liveTelemetry() }.also { it.start() }   // off unless switched on in settings
        holdWifi(l is UdpLink)
        sending = true
        val enc = PacketEncoder()
        // Bluetooth: every small write is its own radio packet, and RFCOMM flow control queues them, which is what
        // made Bluetooth laggy. So on Bluetooth: 60 Hz, nothing sent while the controls don't change (a keep-alive
        // every 50 ms), and each round goes out as one write. USB and Wi-Fi keep 120 Hz.
        val bt = l is BluetoothLink
        val stream = l is StreamLink
        // Wi-Fi: 120 Hz normally, 60 Hz once the slow end of the round trips (95th percentile) stays high, because on a
        // crowded network fewer packets arrive sooner. SendRatePolicy needs it slow for 1 s to drop and good for 5 s to
        // come back, so one stall changes nothing. Lost packets alone don't slow it down: every packet carries the whole
        // state, so more of them is what gets through interference.
        val wifi = l is UdpLink
        val ratePolicy = SendRatePolicy()
        var p95: Int? = null
        var nextP95 = 0L
        var nextSearch = 0L
        var period = if (bt) 16_666_667L else 8_333_333L
        val taps = TapHold(if (wifi || bt) 50_000_000L else 30_000_000L)
        val last = IntArray(8)
        var lastSentAt = 0L
        sender = Thread {
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_DISPLAY)
            var next = System.nanoTime()
            val batch = java.io.ByteArrayOutputStream(256)
            val probe = LoopProbe().also { Perf.sender = it }
            var nextLog = System.nanoTime() + 10_000_000_000L
            try {
                while (sending) {
                    probe.begin()
                    if (dashboard != null) {
                        state.steer = 0f; state.pitch = 0f; state.rudder = 0f; state.throttle = 0f; state.brake = 0f; state.buttons = 0; state.aimY = 0f
                    } else control?.updateState()
                    batch.reset()
                    v2?.let { s -> s.tick(); while (true) { val f = s.outbox.poll() ?: break; if (stream) batch.write(f) else l.send(f) } }
                    val now = System.nanoTime()
                    if (state.mode == Protocol.MODE_SHOOTER) {   // FIRE and AIM are triggers, pressed or not: hold those too
                        val b = taps.hold(state.buttons or (if (state.throttle > 0.5f) Protocol.RT else 0) or (if (state.brake > 0.5f) Protocol.LT else 0), now)
                        state.buttons = b and Protocol.WIRE_BITS
                        if (b and Protocol.RT != 0) state.throttle = 1f
                        if (b and Protocol.LT != 0) state.brake = 1f
                    } else state.buttons = taps.hold(state.buttons, now)
                    if (wifi) {
                        if (now >= nextP95) { p95 = feedback.latency.percentiles()?.get(1); nextP95 = now + 250_000_000L }   // sorts a copy: not every pass
                        period = if (ratePolicy.update(now, feedback.pingMs, p95)) 16_666_667L else 8_333_333L
                        // Nothing back for 3 s: the PC may have a new address. Look for it by name while we keep sending.
                        val heard = feedback.lastFrameAt
                        if (heard != 0L && now - heard > 3_000_000_000L && now > nextSearch) {
                            nextSearch = now + 8_000_000_000L
                            findAgain(l as UdpLink)
                        }
                    }
                    val cur = intArrayOf((state.steer * 32767).toInt(), (state.pitch * 32767).toInt(), (state.rudder * 32767).toInt(),
                        (state.throttle * 65535).toInt(), (state.brake * 65535).toInt(), state.buttons, (state.aimY * 32767).toInt(), state.mode)
                    if (!bt || !cur.contentEquals(last) || now - lastSentAt > 50_000_000L || batch.size() > 0) {
                        cur.copyInto(last)
                        lastSentAt = now
                        val bytes = enc.encode(state)
                        feedback.onSent(enc.lastSeq)
                        val counts = enc.pressFrame(now, v2?.pressCounts() == true)
                        if (stream) { batch.write(bytes); counts?.let { batch.write(it) }; l.send(batch.toByteArray()) }
                        else { l.send(if (wifi) (v2?.wrapInput(bytes) ?: bytes) else bytes); counts?.let { l.send(it) } }
                    }
                    probe.end()
                    if (System.nanoTime() > nextLog) {   // one line every 10 s: adb logcat -s VSPerf
                        nextLog += 10_000_000_000L
                        val st = probe.stats()
                        android.util.Log.i("VSPerf", "sender %.0f Hz, gap p99 %.1f ms max %.1f ms, work mean %.3f ms max %.2f ms".format(st.hz, st.periodP99Ms, st.periodMaxMs, st.workMeanMs, st.workMaxMs))
                    }
                    next += period
                    val wait = next - System.nanoTime()
                    if (wait > 0) Thread.sleep(wait / 1_000_000, (wait % 1_000_000).toInt()) else next = System.nanoTime()
                }
                // Leaving the controls: let go of everything at once instead of waiting for the PC's failsafe.
                ControlState().let { n -> n.mode = state.mode; repeat(3) { l.send(enc.encode(n)) } }
            } catch (e: Exception) {
                if (sending) ui.post { disconnect("Connection lost: ${e.message ?: "PC closed the link"}", retry = true) }
            }
        }.apply { name = "sender"; start() }
    }

    /** Wi-Fi went quiet: search for the same PC (by name) and follow it if its address changed. */
    private fun findAgain(l: UdpLink) {
        val name = settings.lastLinkName.substringAfter('(', "").substringBeforeLast(')')
        Thread {
            val pc = try { Discovery.search() } catch (_: Exception) { emptyList() }.firstOrNull { it.second == name } ?: return@Thread
            if (link !== l || "wifi:${pc.first}" == settings.lastLink) return@Thread
            l.retarget(pc.first)
            settings.lastLink = "wifi:${pc.first}"
        }.apply { isDaemon = true; start() }
    }

    // While playing over Wi-Fi the radio must not nap between packets: power saving adds up to 100+ ms of lag.
    private var wifiLock: android.net.wifi.WifiManager.WifiLock? = null
    private fun holdWifi(on: Boolean) {
        if (!on) { wifiLock?.let { if (it.isHeld) it.release() }; wifiLock = null; return }
        if (wifiLock != null) return
        try {
            val wm = applicationContext.getSystemService(WIFI_SERVICE) as android.net.wifi.WifiManager
            @Suppress("DEPRECATION")
            val mode = if (Build.VERSION.SDK_INT >= 29) android.net.wifi.WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                       else android.net.wifi.WifiManager.WIFI_MODE_FULL_HIGH_PERF
            wifiLock = wm.createWifiLock(mode, "VirtualSteering:play").apply { setReferenceCounted(false); acquire() }
        } catch (_: Exception) { wifiLock = null }   // not allowed on this phone: play without it
    }

    private fun stopControl() {
        voice?.stop(); voice = null
        head?.stop(); head = null; v2?.headSource = null
        sending = false
        holdWifi(false)
        feedback.stop()
        tilt.stop()
        sender?.join(200)
        sender = null
    }

    private fun disconnect(message: String, retry: Boolean) {
        dashboard = null
        stopControl()
        val l = link
        link = null
        Thread { l?.close() }.start()
        showConnect(message)
        if (retry && settings.autoReconnect && settings.lastLink.isNotEmpty()) reconnect(tries = 5)
    }

    private fun hideSystemBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            window.insetsController?.let {
                it.hide(WindowInsets.Type.systemBars())
                it.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else {
            @Suppress("DEPRECATION")
            window.decorView.systemUiVisibility = (View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN
                or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_LAYOUT_STABLE)
        }
    }
}

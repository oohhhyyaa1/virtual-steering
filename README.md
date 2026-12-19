<p align="center"><img src="assets/logo.png" width="120" alt="Virtual Steering logo"></p>

<h1 align="center">Virtual Steering 1.3.9</h1>

<p align="center"><i>Your phone. Your wheel. Your simulator.</i></p>

<p align="center">Turn your Android phone into a <b>steering wheel</b>, <b>flight yoke</b> or <b>shooter controller</b> for any PC game.<br>
The PC sees a normal <b>Xbox 360 controller</b> (or keyboard keys), so it works with any game that supports either.</p>

<p align="center">
  <img src="assets/screenshots/phone-car.png" width="49%" alt="Car mode">
  <img src="assets/screenshots/phone-plane.png" width="49%" alt="Plane mode">
</p>
<p align="center">
  <img src="assets/screenshots/phone-shooter.png" width="49%" alt="Shooter mode with the Xbox button on every control">
  <img src="assets/screenshots/phone-weapon-wheel.png" width="49%" alt="Weapon wheel">
</p>

```
Phone app (Kotlin) ──[ USB | Wi-Fi | Bluetooth ]──► VirtualSteering.exe (C++) ──► virtual Xbox 360 pad / keyboard ──► game
                   ◄── force feedback · game telemetry · profile ──
```

## Why this one?
- **Three controllers in one app.** A wheel with pedals, a flight yoke with throttle and rudder, and a shooter layout with swipe aiming. Each has its own screen instead of one generic gamepad.
- **Made for the game you play.** Presets for GTA 5, Red Dead Redemption 2, Forza, BeamNG.drive, Assetto Corsa, Call of Duty and more name every button by what it does, and show the Xbox button it sends. GTA 5, RDR2 and Watch Dogs switch between driving (or riding) and walking with one tap.
- **It feels analog.** Press a pedal harder for more gas, turn a touch wheel up to 540° each way, or tilt with a 200 Hz gyro filter.
- **The game talks back.** Rumble reaches the phone, and supported games show speed, RPM, gear and lap times on a live dashboard.
- **Cable, Wi-Fi or Bluetooth.** About 2 ms ping over USB. On weak Wi-Fi it holds your steering through short dropouts and replays button taps that got lost.
- **Windows and Linux**, with the same app window on both.
- **Free and open source** (MIT). No ads, no account, no paid extras. The apps talk to each other, plus one look at GitHub a day for a new version, which you can turn off. All the code is here to read.

It is not a replacement for a real force feedback wheel: the phone vibrates, it can't push back against your hands.

## New in 1.3.9

- **Plug and play on the phone**: the app now connects to your last PC by itself when it opens (Wi-Fi, USB or Bluetooth, whichever you used last), so it goes straight to the controller. If the PC is not there it stays on the menu and says so. You can switch this off with "Connect by itself" on the menu.
- **No repeated pop-up**: the pedal pressure calibration is offered once instead of at every start (skip it and the pedals work as sliders; calibrate later in Settings).
- A new user sees "Welcome" instead of "Welcome back".

## New in 1.3.8

- **USB works out of the box on Windows**: the PC download now includes Google's `adb` (unmodified, in the `platform-tools` folder, with a notice that it is Google's software). Before, USB mode silently stayed off if you had no `adb`; the app now also looks again every few seconds and says what is missing.
- **Head tracking**: "straight ahead" is taken again once the phone's sensor has settled, so it no longer starts a few degrees off.
- **Microsoft Flight Simulator**: you can type where `SimConnect.dll` is (Studio > Profiles), and the app searches more places.

## New in 1.3.7

- **Voice race engineer** (phone): spoken lap times, personal bests, low fuel, engine temperature, position changes, pit limiter and high G, with Android's own text-to-speech. Off by default, per game profile. The rules are tested; the speech itself was not heard on a phone yet.
- **Custom vibration patterns** (phone): design your own vibration waveforms (length and strength of each segment), preview them and give them to ABS, engine, gear shift, wheel slip, kerbs and collisions. Android cannot change the frequency; phones without amplitude control play at full strength.
- **Head tracking for OpenTrack** (phone and PC): send the phone's orientation (yaw, pitch, roll; no position) to OpenTrack's "UDP over network" input through the PC app. The phone must be mounted on your head. Format checked against OpenTrack's documentation; not tried with OpenTrack running, and the axis directions are unchecked (invert switches included).
- **Multi-device cockpit** (Wi-Fi): several phones at once with one role each: main controller, button panel, dashboard or head tracking. Off by default. Tested with synthetic datagrams, not with two real phones.
- **Community presets** (phone): browse, preview, install, update and remove presets from this repository's catalogue, which is empty for now. Downloads are checked strictly and nothing is applied automatically.
- **Custom dashboards** (phone): build your own dashboards from widgets (speed, gauges, bars, shift lights, gear, tyres, lap times, status lights), move and resize them, save several, set one per game profile, copy/paste to share. The original dashboard stays as the factory layout. Tested with synthetic data on a phone; not yet with a live game.
- **Telemetry recording and session library** (PC Studio > Sessions): record manually or automatically while driving, keep the sessions locally, rename, delete, export CSV. Tested with synthetic OutGauge data only.
- **Virtual mouse output for shooters** (PC Studio > Profiles): the phone's aim becomes mouse movement, fire and aim become the left and right buttons, optional extra buttons; released on cancel, link loss and shutdown. Off by default. Tested with simulated input and a real cursor on Windows; not tried in a game, and not compiled-and-run on Linux outside CI.
- **Custom actions** (phone): make your own buttons with hold, tap, toggle or long-press behaviour that send one or several Xbox buttons (the PC maps them to keys or mouse buttons as usual); stored per game profile, shareable by clipboard, movable in the layout editor. Toggles are cleared on cancel and focus loss. Checked on the phone and the virtual pad: toggling held A+Y after the finger lifted, a second tap cleared it, backgrounding the app cleared a latch.
- **Microsoft Flight Simulator telemetry** (PC, Windows): a SimConnect adapter (airspeed, altitude, vertical speed, heading, pitch, bank, G, flaps, gear, engine rpm, fuel) that feeds the flight dashboard widgets and recordings. It needs Microsoft's `SimConnect.dll` from the free MSFS SDK. It is not included because Microsoft's SDK licence does not say it may be redistributed; the app searches the usual SDK folders and you can type the file's path in Studio > Profiles. Tested with a fake SimConnect only, not against the simulator; the pitch and bank signs are unverified.
- **Assetto Corsa Competizione and iRacing telemetry** (PC, Windows): new profiles and adapters. They read the games' shared memory by its documented layout; tested on synthetic data only, not yet against the running games, and iRacing's rev limit, traction control and slip are not available.
- **Session analyzer** (PC Studio > Analyzer): graphs with zoom, laps, a two-lap comparison aligned by distance, summary numbers with their formulas, and a rule-based coach that separates observations from suggestions. Tested on synthetic circuits; not yet on recordings from a real game.
Engineering pass on reliability, safety and accuracy. Built and unit-tested in CI; most of it is not yet tried on real games, so treat it as a preview.
- **Safer failsafe**: when the link stalls, buttons and gas let go first, the steering is held a moment and then eased to center instead of snapping.
- **No stuck inputs**: a cancelled touch, losing focus or rotating the phone releases every control, the weapon wheel included. Only one finger drives the camera in shooter mode.
- **Exact tap recovery** with per-button counters (PRESS_COUNTS), also over lossy Wi-Fi.
- **Phone pairing** for Wi-Fi: Studio > Settings > Phone pairing shows a one-time 6-digit code you type in the phone's settings; paired phones sign their input, and you can make the PC refuse unsigned Wi-Fi input. Older phones keep working unless you turn that on. See SPEC-v2.md 2.10 for what it does and does not protect against.
- **Guided steering calibration** and a Steering Lab that shows raw and filtered angle, turn rate, sensor rate and the live response curve. Separate vertical aim speed, per-axis flight settings, steadier analog pedals, a weapon wheel that ticks per slot.
- **Better rumble**: distinct patterns for crashes, gear shifts, ABS, kerbs and the engine, and collision detection that no longer depends on how often the game sends data.
- **Diagnostics**: latency median / 95th / 99th percentile, packet jitter, feedback rate, uptime and recent events in Studio; the phone shows a connection quality word.
- **Screenshots** are paced so they never crowd out controller input, and a broken image is never saved.
- **Quality**: Windows, Linux and Android CI, shared protocol test vectors, a network simulator (`fake_phone --loss ... --seed ...`), performance baselines in `docs/PERFORMANCE.md`, and `AGENTS.md` for contributors.

## New in 1.3.4
- **Weapon wheel** (GTA 5, Red Dead Redemption 2, Watch Dogs): hold WEAPONS and a wheel opens on the phone. Slide to a slot, or tap it with the other hand, and use PREV / NEXT (and PAGE in RDR2) to change the weapon inside it.
- **RDR2 horse setup**: one tap on HORSE / ON FOOT switches between riding (spur, brake, calm, jump, dismount) and walking. Switching no longer resets what you changed in either setup.
- **Faster camera**: the same swipe turns the camera more than twice as far, quick flicks are no longer cut short, and Aim speed now goes up to 400%. New options: look like a stick, separate speed while aiming.
- **More buttons** in the GTA 5 and RDR2 presets: special ability, character wheel, phone, radio, whistle, satchel, journal, eagle eye.
- **Key signs**: every control shows the Xbox button it sends (A, RB, D-pad...), or the keyboard key while the PC app is set to keyboard output. Can be turned off.
- **Better on weak Wi-Fi**: the phone keeps its Wi-Fi awake while you play, short dropouts no longer let go of the controls, taps that got lost are replayed, and the phone finds the PC again if its address changes. In a test with about 30% of the packets lost, holding FIRE went from 5 interruptions in 12 seconds to none, and quick taps that arrived from 15 to 20 out of 25. Update both apps to get all of it.
- **Precise plane mode**: bank and pitch now use real aircraft angles, so leaning the phone back no longer multiplies small movements, and banking no longer pulls the nose up or down. The touch stick has a longer throw for fine corrections.
- **Get the PC app** screen on the phone, for anyone who only has the Android app: what to install, and a button to send the link to the computer.
- **Update notes**: both apps tell you when a new version is out. Nothing is downloaded by itself.
- **AMOLED mode**: pure black background that saves battery on AMOLED screens, with a tiny shift every minute against burn-in. Switch it on from the main menu or the settings.
- **New square look** on the phone, Windows and Linux.
- **Studio on Linux**: the same window as on Windows, with game profiles, automatic game detection and keyboard output.

## New in 1.3.3
- **Bluetooth on Linux**: the Linux app now accepts the phone over Bluetooth too (through BlueZ). Tested on Ubuntu 26.04 driving Slow Roads.

## New in 1.3.2
- **Linux fixes** (tested on Ubuntu 26.04 with XFCE, driving Slow Roads in Firefox): the app could not receive the phone after a restart once USB/adb had been used, and SHOT now works on XFCE.

## New in 1.3.1
- **Lower Bluetooth lag**: fewer, bundled messages over Bluetooth (typical ping about 50 ms instead of 30–160 ms with spikes). USB and Wi-Fi are unchanged.

## New in 1.3: Shooter mode
- **Shooter mode** (pick it on the main screen): a move stick on the left, swipe anywhere on the right to aim (faster swipe = faster turn, finger still = camera stops), a big **FIRE** button you can also drag to aim, **AIM** (tap to aim down sights, tap again to stop), **JUMP**, **CROUCH**, **RELOAD**, **RUN**, plus SWITCH GUN, GRENADE, ABILITY, MELEE, MAP and PAUSE. Push the move stick far up to **lock running**.
- **Shooter presets**: Call of Duty, Apex Legends, Fortnite, Halo Infinite, Battlefield, Overwatch 2, GTA 5, Red Dead Redemption 2 and Watch Dogs rename and re-map the buttons to each game's default controls.
- **DRIVE / ON FOOT**: for games with both (GTA 5, Watch Dogs), one tap on the controller screen switches between the game's car preset and its shooter preset. The Presets menu now shows only the games for the mode you picked (car = driving, plane = flying, shooter = shooting).
- **Aim settings**: aim speed, aim boost (gets slow aim past the game's own dead zone), aim acceleration, invert look, hold or toggle AIM, second FIRE button.
- The PC Studio has Shooter profiles for these games plus PUBG and Destiny 2: when the game starts, the phone switches to Shooter mode by itself.
- **Works across versions**: an older PC app still gets move, fire, buttons and aim left/right (the phone says to update for aim up/down); an older phone app works with the new PC app exactly as before.
- Valorant and Counter-Strike 2 don't accept controllers on PC, so they can't be played this way.

## Earlier updates
### Look, screenshots and tilt
- **New look** on PC and phone: dark dashboard design with cards, ring gauges, switches and slim sliders. The Studio is now sharp on high-DPI screens (125%, 150%).
- **SHOT button**: takes a screenshot of the PC screen from the phone and saves it on **both** devices (`Pictures\Virtual Steering`). Works over USB, Wi-Fi and Bluetooth; it never sends a controller button to the game.
- **More precise tilt**: drift correction no longer pulls a held gentle turn back to center, quicker response on fast turns, highest sensor rate.
- The phone app opens on its menu (Reconnect is one tap); auto-reconnect still covers dropped links.

### Setup and presets
- **Beginner-friendly setup**: a "Get started" guide in the Studio and a welcome screen on the phone; "Find my PC" connects in one tap when there is one PC on the network.
- **Presets** for popular games, your own presets, per-button Xbox mapping, pedal tuning, speed-sensitive steering, cockpit mode.
- **ETS2 / ATS telemetry** through a game plugin (Studio > Game Integrations > Install plugin; not yet tested in the games).

### Profiles, telemetry and Studio
- **Game profiles**: General plus Assetto Corsa, BeamNG.drive, ETS2, ATS, Forza Horizon, MSFS and Slow Roads. The PC detects the running game and switches profile automatically (or pick one by hand). Phone steering, layout and force feedback follow the profile.
- **Live dashboard** on the phone: speed, RPM with shift lights, gear, fuel, temperatures, tyres, lap times, position. Only values the game really reports are shown.
- **Game telemetry**: Assetto Corsa (shared memory), BeamNG.drive / LFS (OutGauge), Forza (Data Out). Setup steps are in Studio > Game Integrations.
- **Force Feedback 2.0**: game rumble mixed with effects from telemetry (engine RPM, ABS, kerbs, collisions, off-road, gear shifts), each with its own strength, threshold and test button. Phone vibration is haptics, not steering torque.
- **Steering Lab**: live view of the phone's tilt and the steering it produces, drift compensation, Precise / Balanced / Arcade presets, soft, linear or aggressive response curves.
- **Layout editor**: drag, resize, fade and rotate controls on the drive screen, with snap, undo/redo, reset and copy/paste to share layouts.
- **Virtual Steering Studio** (PC): Overview, Profiles, Diagnostics, Game Integrations, Dashboard, Force Feedback and Settings pages.
- **Presets**: ready-made setups for Forza Horizon 6 and 5, GTA 5, American Truck Simulator, BeamNG.drive, Assetto Corsa, Assetto Corsa Competizione and Microsoft Flight Simulator, each with in-game setting tips. Edit any of them (Restore default brings it back), create your own, save your current setup, and share presets through the clipboard.
- **Pedal tuning** (dead zone and response curve per pedal), **speed-sensitive steering** (uses real game speed when telemetry is available) and **cockpit mode** (dims the utility buttons, hides the status line).
- **Studio diagnostics**: missing-driver hint and a one-click diagnostic report.
- **Protocol v2** with a handshake: new and old (1.x) phone and PC apps still work together.

<p align="center">
  <img src="assets/screenshots/pc-app.png" width="70%" alt="Virtual Steering Studio">
</p>
<p align="center">
  <img src="assets/screenshots/phone-horse.png" width="49%" alt="RDR2 horse setup">
  <img src="assets/screenshots/phone-amoled.png" width="49%" alt="AMOLED mode">
</p>
<p align="center">
  <img src="assets/screenshots/phone-dashboard.png" width="49%" alt="Phone dashboard">
  <img src="assets/screenshots/phone-presets.png" width="49%" alt="Presets">
</p>
<p align="center"><sub>Studio and dashboard screenshots were taken with simulated BeamNG.drive (OutGauge) test data.</sub></p>

## Features
- **Car mode**: tilt the phone like a wheel, or use the **touch wheel** (up to 540° each way for fine control). Brake and gas sit together under one thumb in touch mode.
- **Plane mode**: tilt for roll and pitch like a yoke, or drag a **touch stick**. Throttle lever, rudder slider and wheel brakes.
- **Analog pedals**: press lightly for a little, harder for more (the app reads how much your thumb flattens; calibrate once), or slide mode.
- **Rumble**: when the game shakes the controller, the phone vibrates.
- **Three connections**: USB (about 2 ms ping), Wi-Fi (auto-finds the PC), Bluetooth. The app reconnects by itself.
- **Keyboard mode** for games without controller support, with a key-mapping editor. Partial steering pulses the key (40% steer = key held 40% of the time).
- **Smooth tilt**: gyro-fused sensor at 200 Hz with an adaptive filter, adjustable smoothing, dead zone and response curve (with a live graph).
- **Customizable layout**: show/hide/rename buttons, swap sides, resize pedals.
- **Failsafe**: if the link drops for 0.3 s (0.7 s on Wi-Fi) everything returns to center, so nothing stays stuck.
- PC app lives in the **system tray**: closing the window keeps it running.

<p align="center">
  <img src="assets/screenshots/phone-connect.png" width="60%" alt="Connect screen">
</p>

If you like it, a star on this repo helps other people find it.

## Setup
1. **PC**: install the [ViGEmBus driver](https://github.com/nefarius/ViGEmBus/releases) (makes the virtual Xbox controller), then run `VirtualSteering.exe`.
2. **Phone**: install `VirtualSteering.apk`, pick **Car**, **Plane** or **Shooter** (and **Tilt** or **Touch** for car/plane), then connect:
   - **USB**: turn on USB debugging. The PC app sets up the link through `adb` by itself.
   - **Wi-Fi**: same network as the PC, tap *Find my PC*. If Windows Firewall blocks it, run `pc\allow-firewall.ps1` as administrator (allows the app on private networks only).
   - **Bluetooth**: pair the phone with the PC once in Windows settings, then pick the PC in the list.
3. Hold the phone in your neutral position and tap **CENTER**.

**Phone app through F-Droid**: in the F-Droid app open Settings > Repositories, tap +, and enter the address below (or open [this link](https://fdroid.link/#https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/fdroid/repo?fingerprint=5B15DB1853CE84C8F4590ED4959ACB58AA3D0BE66191CB8289DD8B1336BC3A53) on the phone). Updates then arrive there too.
```
https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/fdroid/repo?fingerprint=5B15DB1853CE84C8F4590ED4959ACB58AA3D0BE66191CB8289DD8B1336BC3A53
```

### Controls
| | Car | Plane |
|---|---|---|
| Steering | tilt or touch wheel → left stick X | roll → left stick X |
| Pitch | – | tilt top away = nose down → left stick Y |
| Pedals | gas → RT, brake → LT | throttle lever → RT, brakes → LT |
| Rudder | – | slider → right stick X |
| Buttons | gear −/+ (LB/RB), handbrake (A), look back (Y), horn (L3), pause (Start) + optional extras | flaps (D-pad), gear (X), trim (Y/B), pause (Start) + optional extras |

**Shooter**: move stick → left stick, swipe to aim → right stick, FIRE → RT, AIM → LT, JUMP / CROUCH / RELOAD / RUN and the top-row actions → the buttons each game expects (set by its preset).

If a game's default layout doesn't match, remap it in the game's controls menu.

## Linux (PC side)
Two programs: **virtual-steering-studio** is the same window as on Windows, **virtual-steering** is a terminal app with a live status panel for PCs without a desktop. Run one at a time. Both create a virtual **Xbox 360 controller through uinput**, so no driver is needed, and Steam, Proton and SDL games see a normal pad. Game rumble goes back to the phone. Phones connect over **Wi-Fi** (*Find my PC*), **USB** (needs `adb`, from the `android-tools` / `adb` package) or **Bluetooth** (pair the phone in the PC's Bluetooth settings first; building with Bluetooth needs `libsystemd-dev` and `pkg-config`). The Studio adds game profiles, automatic game detection (native and Proton games) and keyboard output. Telemetry works for BeamNG.drive / Live for Speed and Forza (terminal app: `--telemetry outgauge` or `forza`); Assetto Corsa and ETS2 / ATS telemetry is Windows-only.

```bash
sudo apt install cmake g++ git libsystemd-dev pkg-config libglfw3-dev libgl-dev   # or your distro's equivalent
cmake -S pc -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
# once: let your user create the virtual controller without sudo
sudo cp pc/linux/99-virtual-steering.rules /etc/udev/rules.d/
echo uinput | sudo tee /etc/modules-load.d/uinput.conf
sudo modprobe uinput && sudo udevadm control --reload && sudo udevadm trigger
./build/virtual-steering-studio       # the window
./build/virtual-steering              # or the terminal app, --help for options
```
<p align="center"><img src="assets/screenshots/linux-studio.png" width="80%" alt="Virtual Steering Studio on Ubuntu"></p>
<p align="center">
  <img src="assets/screenshots/linux-panel.png" width="44%" alt="Linux app live panel">
  <img src="assets/screenshots/linux-slowroads.png" width="54%" alt="Slow Roads on Ubuntu through the virtual controller">
</p>
<p align="center"><sub>Ubuntu 26.04 (XFCE): the Studio, the terminal app's live panel, and Slow Roads in Firefox driven through its virtual controller. The phone drove it in testing; these captures used scripted test input.</sub></p>

If a firewall is on, allow UDP 28777–28778 for Wi-Fi. SHOT uses `grim` (Wayland), `spectacle`, `scrot`, ImageMagick or `xfce4-screenshooter`, whichever is installed. Every push is built and tested on Ubuntu by GitHub Actions (`.github/workflows/linux.yml`), including a check that a game sees the controller and that rumble reaches the phone.

## Build
Everything builds without Android Studio or Gradle.

**PC app** (Visual Studio Build Tools 2022 + CMake):
```powershell
cmake -S pc -B pc\build -G "Visual Studio 17 2022" -A x64
cmake --build pc\build --config Release
```
`pc\build\Release\fake_phone.exe [ip] [seconds]` sends test input without a phone.

**Phone app**: needs, in `tools/` (not in the repo): Android `platform-tools`, the command-line SDK with `platforms;android-36` and `build-tools;36.0.0` in `tools/android-sdk`, and the Kotlin compiler in `tools/kotlinc`.
```powershell
powershell -ExecutionPolicy Bypass -File android\build.ps1 -Install
```

**Logo / icons**: `assets\make-logo.ps1` regenerates `assets/logo.png` and `pc/res/app.ico`.

Protocol details: [PROTOCOL.md](PROTOCOL.md).

## License
[MIT](LICENSE): use it, change it and share it, as long as the copyright notice stays in.

The PC app uses [Dear ImGui](https://github.com/ocornut/imgui), [nlohmann/json](https://github.com/nlohmann/json) and [ViGEmClient](https://github.com/nefarius/ViGEmClient), which keep their own licenses.

<p align="center"><img src="assets/logo.png" width="120" alt="Virtual Steering logo"></p>

<h1 align="center">Virtual Steering</h1>

<p align="center">Turn your Android phone into a <b>steering wheel</b>, <b>flight yoke</b>, pedals and throttle for any PC game.<br>
The PC sees a normal <b>Xbox 360 controller</b> (or keyboard keys), so it works with any game that supports either.</p>

<p align="center">
  <img src="assets/screenshots/phone-car.png" width="49%" alt="Car mode">
  <img src="assets/screenshots/phone-plane.png" width="49%" alt="Plane mode">
</p>

```
Phone app (Kotlin) ──[ USB | Wi-Fi | Bluetooth ]──► VirtualSteering.exe (C++) ──► virtual Xbox 360 pad / keyboard ──► game
                   ◄──────── rumble + ping ─────────
```

## Features
- **Car mode**: tilt the phone like a wheel, or use the **touch wheel** (up to 540° each way for fine control). Brake and gas sit together under one thumb in touch mode.
- **Plane mode**: tilt for roll and pitch like a yoke, or drag a **touch stick**. Throttle lever, rudder slider and wheel brakes.
- **Analog pedals**: press lightly for a little, harder for more (the app reads how much your thumb flattens; calibrate once), or slide mode.
- **Rumble**: when the game shakes the controller, the phone vibrates.
- **Three connections**: USB (about 2 ms ping), Wi-Fi (auto-finds the PC), Bluetooth. The app reconnects by itself.
- **Keyboard mode** for games without controller support, with a key-mapping editor. Partial steering pulses the key (40% steer = key held 40% of the time).
- **Smooth tilt**: gyro-fused sensor at 200 Hz with an adaptive filter, adjustable smoothing, dead zone and response curve (with a live graph).
- **Customizable layout**: show/hide/rename buttons, swap sides, resize pedals.
- **Failsafe**: if the link drops for 0.3 s everything returns to center, so nothing stays stuck.
- PC app lives in the **system tray**: closing the window keeps it running.

<p align="center">
  <img src="assets/screenshots/phone-connect.png" width="60%" alt="Connect screen">
  <img src="assets/screenshots/pc-app.png" width="32%" alt="PC app">
</p>

## Setup
1. **PC**: install the [ViGEmBus driver](https://github.com/nefarius/ViGEmBus/releases) (makes the virtual Xbox controller), then run `VirtualSteering.exe`.
2. **Phone**: install `VirtualSteering.apk`, pick **Car** or **Plane** and **Tilt** or **Touch**, then connect:
   - **USB**: turn on USB debugging. The PC app sets up the link through `adb` by itself.
   - **Wi-Fi**: same network as the PC, tap *Find my PC*. If Windows Firewall blocks it, run `pc\allow-firewall.ps1` as administrator (allows the app on private networks only).
   - **Bluetooth**: pair the phone with the PC once in Windows settings, then pick the PC in the list.
3. Hold the phone in your neutral position and tap **CENTER**.

### Controls
| | Car | Plane |
|---|---|---|
| Steering | tilt or touch wheel → left stick X | roll → left stick X |
| Pitch | – | tilt top away = nose down → left stick Y |
| Pedals | gas → RT, brake → LT | throttle lever → RT, brakes → LT |
| Rudder | – | slider → right stick X |
| Buttons | gear −/+ (LB/RB), handbrake (A), look back (Y), horn (L3), pause (Start) + optional extras | flaps (D-pad), gear (X), trim (Y/B), pause (Start) + optional extras |

If a game's default layout doesn't match, remap it in the game's controls menu.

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

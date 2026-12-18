# AGENTS.md: how to work on Virtual Steering

For any AI coding agent or new contributor (Claude Code, ChatGPT, Antigravity, Codex, ...). Read this first. It is the working
agreement for this repository: what the project is, how to build and test it, and the rules every change follows.
`AUDIT.md` lists known problems, `SPEC-v2.md` and `PROTOCOL.md` are the protocol, `docs/PERFORMANCE.md` has the baselines.

## What this is
An Android phone becomes a steering wheel, aircraft yoke, gamepad or shooter controller for a Windows or Linux PC.
- `android/` Kotlin app, custom Canvas UI, no AndroidX. Built without Gradle by `android/build.ps1`; CI uses Gradle.
- `pc/` C++17. Windows: Studio window (Dear ImGui + D3D11) + ViGEm virtual Xbox pad. Linux: uinput pad + terminal app + GLFW Studio.
- Wire formats: v1 24-byte input packet (frozen), v2 framed messages (`SPEC-v2.md`). Wi-Fi UDP, USB (adb reverse TCP), Bluetooth RFCOMM.

Data path: sensors/touch -> `ControlView` -> `PacketEncoder` -> link -> PC `UdpServer/TcpServer/BtServer` -> `InputState` ->
output loop -> ViGEm/uinput -> game. Feedback runs the other way: game rumble -> `ForceFeedback` mix -> `FEEDBACK2` -> phone vibrator.

## Rules that never bend
1. **Compatibility.** Keep protocol v1 and v2 working with older phones and PCs. Never change an existing packet layout;
   add optional trailing fields or a new capability bit (see how PRESS_COUNTS, AUTH, heartbeat percentiles were added).
   Keep saved settings and presets; new settings need defaults that reproduce the old behaviour.
2. **Latency first.** No blocking, locks, disk access, logging or allocation in the phone sender loop or the PC output loop.
   Telemetry, dashboards, screenshots and diagnostics must never delay controller input.
3. **Safe on failure.** Lost links, cancelled touches, focus loss and rotation must return every input to neutral
   (`ControlView.releaseAll()`, `InputState::failsafeShape`). Releasing a pedal means exactly 0.
4. **No fake features.** Do not add settings or UI that has no working path to the output. If something is unfinished, say so in
   the docs and the final report.
5. **Verify before claiming.** A change is done when it builds, its tests pass, and CI is green. Say what was NOT verified
   (for example "not tried on a phone"). Never report an untested result as working.
6. **Commits.** Plain messages, imperative, one logical change each. **Do not add `Co-Authored-By` or any AI attribution
   lines** (the owner asked for this). Do not commit `tools/`, `build/`, keys, or the `.docx` files in the repo root.
7. **Security.** Pairing secrets and the trust file are secrets. Never log them. Do not invent crypto: use HMAC-SHA256 as
   in `net/Crypto.cpp` / `javax.crypto`, and keep the golden vectors passing.

## Build and test

Windows PC app (from the repo root, PowerShell). The cmake on PATH may be MSYS's; for a first configure use the Visual Studio one
(`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`):
```
cmake -S pc -B pc/build -A x64
cmake --build pc/build --config Release
pc\build\Release\protocol_test.exe      # protocol, pairing, failsafe, telemetry, impact, FFB, pacing, diagnostics, netsim
pc\build\Release\perf_bench.exe         # timing baseline, prints numbers
pc\build\Release\fake_phone.exe 127.0.0.1 10 --loss 0.1 --jitter 10 --seed 1   # simulated bad network
```
Linux: `cmake -S pc -B build && cmake --build build -j && ./build/protocol_test` (see `.github/workflows/linux.yml`).

Android app: `cd android; .\build.ps1` (needs `tools/kotlinc`, `tools/android-sdk`, in the gitignored `tools/` folder at the repo root).
Install: `tools\platform-tools\adb.exe -s <device> install -r android\build\VirtualSteering.apk`. If two entries show for one phone
(USB and wireless debugging), `-s` is required. The phone must be unlocked once to accept USB debugging.

Pure-Kotlin unit tests run without Android (no Gradle needed). Pattern:
```
tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\<File>.kt android\test\<File>Test.kt -include-runtime -nowarn -d x.jar
java -jar x.jar
```
Logic that can be tested lives in Android-free files: `TiltMath, PlaneAttitude, AimMath, PedalMath, FlightMath, WheelMath, Calibration,
HapticPlan, ShotAssembler, LatencyStats, LoopProbe`. Keep new logic there, not inside `ControlView`/`MainActivity`, and add a test
in `android/test/` plus a step in `.github/workflows/android.yml`.

CI (all must be green before you call work done): `Linux`, `Android`, `Windows` (build, `protocol_test`, perf bench, app-starts check, package),
plus the F-Droid workflows. Check with `gh run list`, `gh run watch <id> --exit-status`.

## How to make a change (the workflow that has worked here)
1. Read the code path end to end first (UI -> state -> encoder -> network -> PC -> output). Do not trust README claims.
2. Measure before optimizing (`docs/PERFORMANCE.md`): run `perf_bench`, the Studio Diagnostics page, `adb logcat -s VSPerf`.
3. Make the smallest change that fixes the root cause. Extract pure logic so it can be tested.
4. Add a regression test for every bug fixed. For protocol work, add a case to `pc/tools/protocol_test.cpp` and, if both
   languages are involved, a golden vector checked on both sides.
5. Build both platforms you touched, run the tests, then commit, push and read the CI result.
6. Update the docs that describe what you changed (`SPEC-v2.md`, `README.md`, `docs/`). Numeric claims must be re-verified.

## Where things are
| Area | Files |
|---|---|
| Touch, shooter, weapon wheel, pedals | `android/.../ControlView.kt` + `AimMath, PedalMath, WheelMath, FlightMath` |
| Sensors, steering | `Tilt.kt`, `TiltMath.kt`, `PlaneAttitude.kt`, `Calibration.kt`, steering lab in `Dialogs.kt` |
| Protocol | `Protocol.kt`, `ProtocolV2.kt` / `pc/src/Protocol.h`, `pc/src/net/ProtocolV2.h`, `Session.cpp` |
| Input state, failsafe, jitter | `pc/src/InputState.cpp` |
| Pairing | `pc/src/net/Crypto.*`, `Trust.*`, `UdpServer.cpp`; `Pairing.kt` |
| Telemetry, collision | `pc/src/telemetry/` (`Impact.h`) |
| Force feedback | `pc/src/feedback/ForceFeedback.cpp`, `HapticPlan.kt`, `Feedback.kt` |
| Screenshots | `pc/src/Screenshot.*`, `net/ChunkPacer.h`, `Session.cpp`, `ShotAssembler.kt` |
| USB bridge | `pc/src/net/Adb.cpp`, `pc/src/linux/AdbLinux.cpp` |
| Studio UI | `pc/src/studio/Studio.cpp` |
| Network simulation | `pc/tools/NetSim.h`, `fake_phone.cpp` |

## Known gaps (do not claim these work)
Unverified on real hardware: pairing end to end, Linux pad on real games, weapon-wheel release hold, haptic envelopes, calibration
dialog layout. Not started: virtual mouse output, new telemetry adapters (ACC, iRacing), wheel-slip data, on-screen yoke accuracy,
adaptive transport (lower send rate only on a sustained bad tail), community preset sharing, splitting `ControlView.kt` and `Studio.cpp`.

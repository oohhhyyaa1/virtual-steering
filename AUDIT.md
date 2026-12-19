# Virtual Steering: engineering audit (partial)

Status: **partial**. Read so far: `InputState`, `Session`, `UdpServer`, `Adb` (both OS), the touch handling in `ControlView.kt`, thread starts in `main.cpp` and the Linux mains, and parts of `UinputPad`. Not yet read: telemetry adapters, ForceFeedback, Profiles, Tilt/PlaneAttitude, Presets, Dialogs, Studio UIs, BtServer/TcpServer, screenshot code. Nothing below marked "confirmed" is a guess; "suspected" means I have not traced it to the end.

## Pipeline as read in code
Phone touch/sensors -> `ControlView` -> `Packet` (v1 frame, v2 messages beside it) -> `Links` (UDP/TCP-over-ADB/RFCOMM) -> `UdpServer`/`TcpServer`/`BtServer` -> `InputState::submit` -> output loop reads `InputState::snapshot()` -> ViGEm (Win) / uinput (Linux).
Feedback: game rumble -> `InputState::setRumble` -> `Session::outgoing` -> `ForceFeedback::mix` (+ telemetry) -> `FEEDBACK2` -> phone vibrator.

## Status (updated after the Phase 1-4 engineering pass)
CI is green on Linux, Android and Windows. "Fixed" means implemented, unit-tested and built; very little has been exercised on real games or a
real PC-phone session yet. See `AGENTS.md` "Known gaps" for what is unverified.

| # | Problem | Status |
|---|---------|--------|
| 1 | ADB timeout did not cover pipe reads (Windows and Linux) | Fixed (no hang regression test: `runCapture` is not unit-testable yet) |
| 2 | ACTION_CANCEL left wheel/aim/throttle fingers stuck | Fixed: `ControlView.releaseAll()` + `TouchOwnership` / `WeaponWheelState`, tested |
| 3 | Aim and fire fingers shared camera state | Fixed: single camera owner, `ShooterAim`, tested |
| 4 | No cleanup on rotation / focus loss / detach | Fixed (`releaseAll()` from all of them) |
| 5 | Two taps between packets invisible to 1-bit parity | Fixed for new phones: PRESS_COUNTS; old phones keep parity |
| 6 | Phone restart reusing seq within the failsafe window dropped | Open (narrow) |
| 7 | One failsafe timeout for everything | Fixed: per-input policy with ease-out, tested |
| 8 | Unchecked uinput ioctls / writes | Fixed (Linux CI builds and runs the pad test) |
| 9 | Detached screenshot threads | Fixed: owned `ShotWorker` |
| 10 | No v2 message sequence checks, endless screenshot retries | Fixed (stale/duplicate dropped, 30-round cap) |
| 11 | Output loop could starve behind the network thread | Fixed: reader priority (measured on CI, `docs/PERFORMANCE.md`) |
| 12 | Collision detection depended on sample rate; AC ABS/TC never set; Forza max rpm 0 reported valid | Fixed, tested with synthetic data (not real games) |
| 13 | Vibration restarted every 100 ms, cutting patterns | Fixed: `HapticPlan` |
| 14 | Screenshot burst traffic, no chunk/JPEG validation, total-time deadlines | Fixed (pacing, `ShotAssembler`, stall timeouts) |
| 15 | Sender dropped to 60 Hz on one slow ping | Fixed: `SendRatePolicy` (95th percentile + hysteresis) |

## Security
- **Wi-Fi had no authentication.** Now optional pairing (SPEC-v2.md 2.10): signed input, trusted-phone list, "Require pairing" refuses unsigned input and unauthenticated screenshot requests and stops a stranger replacing a driving phone. Default stays open so older phones work. Not done: encryption, QR entry, multi-PC phones, an audited crypto library (portable HMAC-SHA256 checked against NIST/RFC vectors and Java).
- Bluetooth and USB: unchanged. USB is localhost only; Bluetooth relies on OS pairing.

## Still open
Phone restart seq edge case (6); virtual mouse output; more telemetry adapters (ACC, iRacing); wheel-slip data; on-screen yoke accuracy; splitting the rest of `ControlView.kt` (drawing, layout) and `Studio.cpp`; adaptive input frequency for Bluetooth; telemetry recording and dashboards; community preset sharing; live-session performance numbers (battery, GC, rendering); real-game verification of everything above.

## Original audit (kept for history)
### Confirmed bugs (as found)
| # | Where | Problem | Status |
|---|-------|---------|--------|
| 1 | `pc/src/net/Adb.cpp` `runCapture` (Win), `linux/AdbLinux.cpp` (popen) | Timeout only covered the process wait, after a blocking read to EOF. A hung adb blocked the USB thread forever. | **Fixed** (Windows build + protocol_test pass; Linux uncompiled) |
| 2 | `ControlView.kt:672` ACTION_CANCEL | Cancel releases only `byPointer` keys. Fingers tracked only in `wheelFingers`/`wheelPid`/`dragStart`/`lookFrom` are not in that map, so the weapon wheel can stay open with its buttons held after a cancel. | Open |
| 3 | `ControlView.kt` AIM/FIRE `track` | Aim and fire fingers write the same `fingerVX/VY`, `lookX/Y` and `aimLock`. A drag on the fire finger moves the camera. Releasing either finger zeroes `lookX/Y` even when the other still aims. | Open |
| 4 | `ControlView.kt:496` | `onSizeChanged` rebuilds `controls` while `byPointer` still holds the old `Ctl` objects. There is no `onDetachedFromWindow`/`onWindowFocusChanged` cleanup. After a rotation or a focus loss a pressed control can stay stuck. | Open (suspected on focus loss, confirmed on rebuild) |
| 5 | `InputState.cpp` `noticeLost` | Press detection is 1-bit parity per button. Two complete presses between received packets flip the bit twice and are invisible. Replay is capped at 3. | Open (design limit) |
| 6 | `InputState::submit` | A phone that restarts and resets its seq within the failsafe window is dropped as out-of-order until its seq passes the old one. | Open (suspected, narrow) |
| 7 | `InputState` failsafe | One timeout (300 ms, 700 ms on Wi-Fi) for everything; after it the whole packet goes neutral. No per-input policy (e.g. throttle vs buttons). | Open (design) |
| 8 | `linux/UinputPad.cpp:44-57,112` | The `UI_SET_*` ioctls and the event `write` are unchecked (`(void)!write`). A failed or short write is silent. | Open |
| 9 | `main.cpp:324`, `linux/main.cpp:121`, `studio_main.cpp:266` | Detached screenshot threads capture `hub`/`activity` by reference. Shutdown during a capture is use-after-scope. | Open |
| 10 | `Session::onMessage` | No sequence check on v2 messages: duplicates and stale ones are handled as new. `ShotNeed` can restart the 20 s deadline indefinitely. | Open |

## Security
- **No authentication on any transport I read.** `UdpServer` accepts any datagram from any LAN host. A datagram from a new address makes that host the active peer (`session.reset(); peer = from`), so anyone on the network can take over the controller, or send `ShotRequest` and receive a screenshot of the PC. Needs a pairing design (code/QR + session key + MAC) with an explicit v1 fallback toggle.
- Bluetooth and ADB-reverse paths: not audited yet. ADB-reverse is localhost-only on the PC, which is a smaller exposure.

## Performance: what to measure (nothing measured yet)
- Android: sender-loop interval and jitter, sensor rate per device, allocations in `onDraw`/`track`, `RectF(it.rect)` allocated per control per `hit()` call.
- PC: `snapshot()` lock hold time, output-loop frequency, `Session::outgoing` allocates `vector`s per datagram.

## Roadmap (Phase 1 order)
1. Touch cleanup: one `releaseAll()` used by CANCEL, focus loss, detach, resize, mode change (bugs 2, 4). Separate per-pointer aim state (bug 3).
2. Reliable button events: v2 per-button counters behind a new capability, v1 parity kept.
3. v2 sequence validation and replay window (bug 10).
4. Per-input failsafe policy (bug 7).
5. Owned screenshot worker joined at shutdown (bug 9). Checked uinput calls (bug 8).
6. Pairing/authentication (design first, new capability, documented v1 path).

## Tests to add
- C++: `runCapture` with a hanging child (needs extraction into a shared helper); press-loss cases (1, 2+ lost, dup, reorder, seq wraparound); failsafe neutralization per input; v2 stale/duplicate messages.
- Kotlin: touch ownership and cancel (needs the touch logic extracted from `ControlView` into a pure class); steering curve and filter maths. Gradle has no unit-test source set wired; only `android/test/PlaneAttitudeTest.kt` exists, and I could not run Android builds here (no gradle/kotlinc on PATH).

## Status: v1.3.7 feature expansion (added with the features)
| Feature | State | Tests | Not verified |
|---|---|---|---|
| Custom dashboards, recording, analyzer, virtual mouse, custom actions | done | Kotlin/C++ unit tests, CI | live games; mouse clicks; Linux mouse |
| ACC and iRacing adapters | done | synthetic memory images | the running games |
| Microsoft Flight Simulator (SimConnect) | done | fake SimConnect, wire layout, recording, phone parser, real loader without a sim | real DLL and simulator; pitch/bank sign |
| Voice race engineer | done | rules and queue | speech heard on a phone |
| Custom vibration patterns | done | model, conversion, planner | felt in a game |
| Head tracking to OpenTrack | done | maths, datagram bytes, session path, pairing rule | OpenTrack running; axis directions |
| Community presets | done (catalogue empty) | validation, URL rules, index | a real download |
| Multi-device cockpit | done (Wi-Fi, 4 devices) | router with synthetic datagrams | two real phones |

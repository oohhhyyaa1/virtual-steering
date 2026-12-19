# Virtual Steering 2.0: implementation spec (Phase 1 contract)

This is the engineering contract for Phase 1 of the 2.0 blueprint: **protocol v2** and the **profile format**.
Nothing here changes the code yet. v1 (see `PROTOCOL.md`) stays valid and unchanged.

## Ground rules
1. The 24-byte v1 input packet **is** the v2 INPUT message. The hot path (phone 120 Hz → PC 250 Hz → ViGEm) does not change at all.
2. All new traffic uses a separate envelope with its own magic, so an old receiver skips it the same way it skips noise (old stream decoders resync on `'V''S'`; old UDP code drops datagrams with the wrong magic).
3. v2 is used only after both sides send HELLO. Until then each side speaks pure v1.
4. Telemetry, profile and settings messages are **never** needed for steering. The input failsafe (300 ms, 700 ms over Wi-Fi since 1.3.4) does not depend on them.
5. Little-endian everywhere. Strings are UTF-8, length-prefixed (`u8 len` + bytes), never NUL-terminated.

## 1. Message envelope (everything except INPUT and v1 FEEDBACK)

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u16 | magic | `0x4D56` (bytes `'V' 'M'`) |
| 2 | u8 | type | see table below |
| 3 | u8 | flags | bit0 = needs ACK; others 0 |
| 4 | u16 | length | payload bytes, 0..1024 |
| 6 | u16 | msgSeq | per-sender counter, per type |
| 8 | … | payload | `length` bytes |
| 8+len | u16 | crc | CRC-16/CCITT-FALSE over bytes 0..8+len-1 |

- **UDP**: exactly one message per datagram. A datagram whose size ≠ `10 + length` is dropped.
- **Streams (USB, Bluetooth)**: messages are back-to-back, mixed with v1 INPUT/FEEDBACK frames. The decoder looks at the magic: `VS` → 24 bytes, `VF` → 8 bytes, `VM` → read the header, wait for `10 + length` bytes, check CRC. On a bad CRC or `length > 1024`, skip one byte and resync. Partial frames wait for more bytes; several frames in one read are all processed.
- Unknown `type` with a valid CRC: ignore it (forward compatibility).

## 2. Message types

| type | Name | Direction | Rate | Payload |
|---|---|---|---|---|
| — | INPUT | phone → PC | 120 Hz | v1 24-byte packet, unchanged (not enveloped) |
| — | FEEDBACK v1 | PC → phone | per packet, ≤25 Hz | v1 8-byte frame, unchanged (sent to v1 phones only) |
| 0x01 | HELLO | both | at connect, then every 2 s until acked | §2.1 |
| 0x02 | FEEDBACK2 | PC → phone | up to 100 Hz, only when changed or every 100 ms | §2.2 |
| 0x03 | TELEMETRY | PC → phone | ≤30 Hz | §2.3 |
| 0x04 | PROFILE | PC → phone | on change, repeated every 1 s until acked | §2.4 |
| 0x05 | PROFILE_ACK | phone → PC | reply | §2.4 |
| 0x06 | SETTINGS | both | on change | §2.5 |
| 0x07 | HEARTBEAT | both | 1 Hz | §2.6 |
| 0x08 | SHOT_REQUEST | phone → PC | on tap | §2.7 |
| 0x09 | SHOT_INFO | PC → phone | once | §2.7 |
| 0x0A | SHOT_DATA | PC → phone | 4 per INPUT | §2.7 |
| 0x0B | SHOT_NEED | phone → PC | as needed | §2.7 |
| 0x0C | KEYS | PC → phone | on change, repeated every 3 s | §2.8 |
| 0x0D | PRESS_COUNTS | phone → PC | 150 ms after a press (every 25 ms), else 1 s | §2.9 |
| 0x0E | SIGNED_INPUT | phone → PC | every input packet, Wi-Fi, paired phones | §2.10 |

### 2.1 HELLO
| Type | Field |
|---|---|
| u8 | protoVersion = 2 |
| u8 | role: 0 phone, 1 PC |
| u32 | capabilities bitmask: bit0 FEEDBACK2, bit1 TELEMETRY, bit2 PROFILE, bit3 SETTINGS, bit4 HEARTBEAT, bit5 SCREENSHOT, bit6 SHOOTER, bit7 KEYS, bit8 PRESS_COUNTS, bit9 AUTH |
| str | appVersion, e.g. `"2.0.0"` |
| str | deviceName |

Negotiation: the phone sends HELLO right after connecting (and keeps sending v1 INPUT meanwhile). A v2 PC answers with its own HELLO and from then on uses the **intersection** of capabilities. If no HELLO comes back within 2 s × 3 tries, the phone stays v1. A PC that never receives HELLO keeps sending v1 FEEDBACK. Reconnecting restarts negotiation.

### 2.2 FEEDBACK2 (replaces v1 FEEDBACK once negotiated)
| Type | Field | Meaning |
|---|---|---|
| u16 | echoSeq | INPUT `seq` for ping, same as v1 |
| u8 | nativeLarge | game rumble, heavy motor, 0..255 |
| u8 | nativeSmall | game rumble, light motor, 0..255 |
| u8 | mixed | final intensity after the effect mixer, 0..255 (phone vibrates at this) |
| u8 | pattern | 0 steady, 1 pulses (ABS), 2 buzz (engine), 3 click (gear shift), 4 impact (crash), 5 rough (kerb / off-road), 6 slip (tyres sliding, Forza only for now). Unknown numbers play as steady. |
| u16 | durationMs | reserved: the PC sends 160. The Android app does not use it; it plays each pattern's own waveform and stops when frames stop (300 ms without a frame cancels). |

Sent right after an INPUT arrives (keeps ping accurate) but rate-capped at 100 Hz, versus v1's 25 Hz.

### 2.3 TELEMETRY
| Type | Field | Unit / notes |
|---|---|---|
| u32 | validMask | one bit per field below, bit order = row order; **0 = unavailable, not zero** |
| u32 | timestampMs | PC monotonic ms |
| u8 | gameId | see §4 table |
| u8 | sessionState | 0 none, 1 menu, 2 driving, 3 paused, 4 replay |
| f32 | speed_mps | |
| f32 | rpm | |
| f32 | maxRpm | |
| i8 | gear | -1 R, 0 N, 1..n |
| f32 | fuel_l | |
| f32 | fuelCap_l | |
| f32 | engineTemp_c | |
| f32 | oilTemp_c | |
| f32[4] | tyreTemp_c | FL FR RL RR (one valid bit for all four) |
| u16 | lap | |
| u32 | lapTimeMs | current lap |
| u32 | lastLapMs | |
| u32 | bestLapMs | |
| u8 | position | |
| u8 | flags | bit0 ABS active, bit1 TC active, bit2 pit limiter, bit3 off-track |
| f32 | throttle | game-side, 0..1 |
| f32 | brake | game-side, 0..1 |
| f32 | steer | game-side, -1..1 |

Fixed layout, 86 bytes. Valid bits follow row order from `speed_mps` (bit 0) to the inputs (bit 15, one bit for throttle/brake/steer); `lap`, `lapTimeMs`, `lastLapMs`, `bestLapMs`, `position`, `flags` are bits 9–14. The phone marks the dashboard "stale" if no TELEMETRY arrives for 1 s and hides fields whose valid bit is 0.

### 2.4 PROFILE / PROFILE_ACK
PROFILE: `str profileId`, `str displayName`, `u8 mode` (0 car, 1 plane, 255 = keep the phone's current mode), `u8 reason` (0 auto-detect, 1 manual, 2 game closed → general).
PROFILE_ACK: `str profileId`, `u8 result` (0 applied, 1 unknown id → phone created it from General defaults, 2 rejected by user lock).

The phone never applies a profile mid-steer: it waits until throttle and brake are both 0 or 2 s pass, so the car doesn't jump. Studio shows "pending" until the ACK arrives.

### 2.5 SETTINGS
`str key`, `u8 valueType` (0 bool, 1 i32, 2 f32, 3 str), value. Used for the few values both sides care about (`units`, `rumbleStrength`). Last writer wins, scoped to the active profile.

### 2.6 HEARTBEAT
`u32 uptimeMs`, `u16 rxRate` (packets/s the sender currently receives), `u16 lossPermille`, and from phones `u16 pingMs` (0xFFFF = unknown; receivers must accept heartbeats without it), followed by `u16 p50Ms, u16 p95Ms, u16 p99Ms`: the spread of the phone's last ~500 round trips (0xFFFF = fewer than 20 samples; receivers must accept heartbeats that end after pingMs). The PC adds its own view: packet-gap jitter, packet and feedback rates, last packet and heartbeat age, uptime. Feeds the diagnostics screens. Connection health: **connected** if loss < 2 % and ping < 80 ms; **unstable** if either is exceeded or a heartbeat is missed; **disconnected** after 3 missed heartbeats or the input failsafe firing.

### 2.7 Screenshots (capability bit5)
The phone sends SHOT_REQUEST `u8 id`. The PC captures the primary monitor (scaled to at most 1920 px wide), saves a JPEG in `Pictures\Virtual Steering`, and answers SHOT_INFO `u8 id, u8 ok, u32 size, u16 chunks, str fileName`, then SHOT_DATA `u8 id, u16 index, bytes` (1000-byte chunks, paced per transport, see 2.11, so input and feedback keep flowing). When no chunk arrived for 0.4 s the phone sends SHOT_NEED `u8 id, u16 count, u16 index × count` with the missing chunks (UDP may drop some); `count = 0` means complete. The phone saves the same file name in `Pictures/Virtual Steering`. Giving up: see 2.11. Peers without bit5 never send or receive these messages.

### 2.8 KEYS (capability bit7)
Lets the phone label its controls with what the PC really sends. `u8 outputMode` (0 controller, 1 keyboard, 2 both), `u8 count`, then `str` × count for the car / shooter key map and `str` × count for the plane map, in the order of `KeyAction` in `pc/src/Keyboard.h` (empty = no key). The phone shows key names only for outputMode 1, Xbox buttons otherwise.

## 3. Threading rules (PC)
- Network threads decode and hand INPUT to `InputState` exactly as today.
- Every other message goes into a lock-free single-producer queue consumed by a new `ServiceThread` (profiles, detection, telemetry). Nothing in that thread touches the 250 Hz output loop except `std::atomic` reads.
- Game adapters run on their own thread each. A crash or hang there only flips the adapter state to `error`; steering is unaffected.

## 4. Profiles

### 4.1 Storage
- **PC**: `%APPDATA%\VirtualSteering\profiles\<id>.json` (PC-side fields). The existing `VirtualSteering.ini` is migrated into `general.json` on first run and then left untouched as a backup.
- **Phone**: `SharedPreferences` file `profile_<id>` (phone-side fields). The existing prefs become profile `general` on first run, with no setting lost.
- Both sides share only the **profile id** and the display name. `general` always exists, cannot be deleted, and is the fallback.

### 4.2 Built-in ids
| id | gameId | Detected exe(s) | Adapter |
|---|---|---|---|
| `general` | 0 | — | none |
| `assetto-corsa` | 1 | `acs.exe` | shared memory `Local\acpmf_physics` / `acpmf_graphics` / `acpmf_static` |
| `beamng` | 2 | `BeamNG.drive.x64.exe` | OutGauge UDP |
| `ets2` / `ats` | 3 / 4 | `eurotrucks2.exe` / `amtrucks.exe` | SCS telemetry SDK plugin |
| `forza-horizon` | 5 | `ForzaHorizon5.exe` | Data Out UDP |
| `msfs` | 6 | `FlightSimulator.exe` | SimConnect |
| `slow-roads` | 7 | `slowroads.exe` | none (controller only) |

### 4.3 PC profile JSON (`schemaVersion` 1)
```json
{
  "schemaVersion": 1,
  "id": "assetto-corsa",
  "name": "Assetto Corsa",
  "detect": { "exe": ["acs.exe"], "enabled": true },
  "mode": "car",
  "output": {
    "mode": "controller",
    "invertPitch": false,
    "rudderOnBumpers": false,
    "keys": { "steerLeft": "A", "steerRight": "D", "gas": "W", "brake": "S" }
  },
  "adapter": { "type": "ac_shm", "enabled": true, "rateHz": 30, "options": {} },
  "feedback": {
    "masterStrength": 1.0,
    "native": { "enabled": true, "strength": 1.0 },
    "effects": {
      "rpm":      { "enabled": true,  "strength": 0.4, "threshold": 0.85 },
      "abs":      { "enabled": true,  "strength": 0.8, "threshold": 0.0 },
      "kerb":     { "enabled": true,  "strength": 0.7, "threshold": 0.1 },
      "collision":{ "enabled": true,  "strength": 1.0, "threshold": 2.0 },
      "slip":     { "enabled": false, "strength": 0.5, "threshold": 0.15 },
      "offroad":  { "enabled": true,  "strength": 0.5, "threshold": 0.0 },
      "shift":    { "enabled": true,  "strength": 0.6, "threshold": 0.0 }
    }
  },
  "dashboard": { "units": "metric", "layout": "race" }
}
```
Rules: unknown keys are kept on save; a missing key falls back to the `general` value, then to built-in defaults; a file that fails to parse is renamed `<id>.json.bad` and the profile is recreated from defaults (logged in Diagnostics).

### 4.4 Phone profile fields
Phone profiles reuse today's per-mode keys in `Settings.kt` (`range`, `rangeTouch`, `pitchRange`, `deadzone`, `expo`, `invertPitch`, `touchSteering`, `wheelSelfCenter`, `swapSides`, `pedalWidth`, `buttonHeight`, button shown/label) plus new keys added by later phases (`layoutId`, `dashWidgets`, gyro drift settings). Export/import is the same key set as JSON with `"schemaVersion": 1` and `"id"`.

## 5. Game detection (PC)
- Every 2 s, on the service thread: `CreateToolhelp32Snapshot`, match exe names (case-insensitive) against enabled profiles.
- Exactly one match → activate it. Several → keep the current one if it is still running, otherwise take the first in Studio order. None → `general` after a 5 s grace period (so a game restart doesn't flap).
- A manual selection in Studio pins that profile until the user picks "Auto" again.

## 6. Tests required before Phase 1 is done
| Test | Pass condition |
|---|---|
| Old phone APK → new PC | Steering, rumble and ping work; PC never sends a `VM` frame |
| New phone → old PC (v1.0.0 exe) | Steering, rumble and ping work; phone gives up HELLO after 3 tries |
| `fake_phone --v2 --garbage` | Random bytes, truncated frames, bad CRCs and 1 KB+ lengths never desync INPUT on TCP |
| `fake_phone --loss 20 --delay 50` | No stuck axes; failsafe centers within 300 ms of the stream stopping |
| Launch/close `slowroads.exe` | Profile goes to `slow-roads` within 2 s, back to `general` 5 s after exit; phone ACKs both |
| Profile switch while steering | Applied only after the pedals are released or 2 s pass |
| Kill the service thread / adapter | Output loop keeps 250 Hz; steering unaffected |
| All three transports | The rows above pass on USB, Wi-Fi and Bluetooth |
| Shared vectors | `tests/protocol_vectors.bin` round-trips identically in Kotlin and C++ (one file of known-good frames, CRCs included) |

## 7. Phase 1 work order
1. `pc/src/net/ProtocolV2.{h,cpp}` + `android/.../ProtocolV2.kt`: envelope, CRC, encode/decode, shared test vectors.
2. Stream decoders accept `VM` frames; UDP servers route them; HELLO negotiation on both sides.
3. HEARTBEAT + Diagnostics data model (both sides).
4. PC `ProfileManager` (JSON load/save, INI migration) + `GameDetector`.
5. PROFILE / PROFILE_ACK; phone `ProfileManager` with prefs migration.
6. Studio: profile picker (Auto / manual) on the existing ImGui window.
7. Run the test table, then release 1.1.0.

JSON parsing on the PC: a small vendored single-header parser (e.g. nlohmann/json via FetchContent, header-only). On Android: `org.json`, built into the platform, so it adds no dependency.

## 8. Implemented in 2.0 (Phases 1–6)
- **Telemetry adapters (PC)**: Assetto Corsa shared memory, OutGauge UDP 4444 (BeamNG.drive, LFS), Forza Data Out UDP 5300. ETS2/ATS (SCS SDK) and MSFS (SimConnect) are listed in Studio as "not supported yet": controller only.
- **Force feedback**: the PC mixes native rumble with RPM, ABS, kerb/surface, collision, off-road and gear-shift effects (per profile, `feedback` in the profile JSON) and sends the mixed level plus a pattern (steady / pulses / buzz / click / impact / rough / slip; priority crash > ABS > shift > slip > surface > engine) in FEEDBACK2. Wheel slip is defined but no adapter provides slip data yet.
- **Phone**: Steering Lab (live tilt view, drift compensation, presets, response curves), on-screen layout editor (normalized positions per mode and profile, undo/redo, snap, fade, rotate, copy/paste JSON), full-screen dashboard (controls send neutral input while it is open), drawn icons instead of emoji.
- **Studio**: Overview, Profiles (create/duplicate/import/export/restore/delete, auto/manual), Diagnostics (graphs, loss, latency, heartbeat), Game Integrations (per-game adapter status and setup steps), Dashboard preview, Force Feedback (per-effect tests and live meters), Settings (output, keys, start with Windows, firewall).

### Shooter mode (capability bit6)
INPUT `mode = 2`. Left stick = `steer` (move X) and `pitch` (move Y, + = forward); right stick X = `rudder`; right stick Y = the first
int16 of the old `reserved` field (offset 20, + = look up); RT = `throttle` (fire), LT = `brake` (aim down sights). The PC ignores its
invert-pitch and rudder options in this mode. PCs without bit6 read the packet like car mode: move, triggers, buttons and aim X still
work, aim Y is dropped, and the phone tells the user to update. Phones without bit6 never send mode 2 and always leave offset 20 zero.
A PC profile may carry mode 2 ("shooter"); phones without bit6 ignore it.

### 2.9 PRESS_COUNTS (capability bit8)
Replaces the 1-bit-per-button parity in the input packet (`presses`, which stays for v1 phones and PCs). Parity cannot
see two complete taps between two received packets; counters can.

| Type | Field |
|---|---|
| u16 | seq of the input packet this snapshot follows |
| u8 | n, must be 16 (a message with another n is ignored) |
| u8 × n | running press count per signal (bit order of `presses`; 14 = LT, 15 = RT in shooter mode), mod 256 |

PC rules: the first message after HELLO (or after a stall) is only a starting point. Later, per button,
`missed = (count - base) mod 256 - rising edges seen in received packets`; each missed tap is replayed once (50 ms
down, 35 ms up, at most 8 queued). A message for a packet we have not received yet waits for it; one for a packet
already passed is ignored (counters are cumulative, the next repeat covers it). A delta of 128 or more is treated as stale.
Once a phone has sent counters, parity replay is off for that phone.

### 2.10 Pairing and SIGNED_INPUT (capability bit9)
Goal: stop other devices on the network from driving the PC or asking for screenshots. Not a goal: hiding the data
(nothing is encrypted) or stopping a network attacker from disturbing a connection (denial of service).

**Pairing code.** Studio shows 6 random digits, valid 10 minutes, for one phone, and cancelled after 5 wrong signed packets for it.
Behind the short code: the PC picks a random 8-byte salt; the key id is the first 4 bytes of the salt and the secret is the first
16 bytes of PBKDF2-HMAC-SHA256(code, salt, 100000 iterations). The user types the 6 digits on the phone; the code never crosses the
network. The phone connects over Wi-Fi, says HELLO with a zero key id, the PC answers with the salt (public) in its HELLO trailer,
the phone derives the same key, remembers it (key id + secret, in private app storage; the digits are discarded) and says HELLO
again with that key id. The first verified signed packet turns the pending code into a trusted phone (`trusted_phones.txt`, plain
text: protect it like a password file). Older PCs showed a 32-letter code that *is* the key: phones still accept it.

*Strength, honestly.* Against someone who can send packets (active attacker): the code is cancelled after 5 wrong guesses, so
guessing 10^6 codes online is not practical. Against someone who can also *record* the traffic of your pairing and later
traffic (passive eavesdropper): there is no way around testing guesses offline with a 6-digit secret; PBKDF2 makes each guess
cost about 0.1 s of CPU (far less on a GPU), so that attacker can recover the key in hours to days. A real PAKE (SPAKE2/SRP)
would close that gap and is not implemented. Pair on a network you trust.

**HELLO trailers (optional; older peers ignore them).**
- Phone → PC, after the device name: `u8 1`, keyId[4] (zeros = "I only have a code"), phoneNonce[16] (random per connection).
- PC → phone, after the device name: `u8 flags` (bit0 = the PC knows the key, bit1 = pairing required, bit2 = a pairing is open),
  pcNonce[16], and when bit2 is set the 8-byte salt.
- A PC that requires pairing answers a HELLO at once and says nothing else (no telemetry, keys, profile or heartbeat) until the phone has signed one packet.

**Session key** = HMAC-SHA256(secret, "vs-session-1" ‖ phoneNonce ‖ pcNonce). Fresh nonces on every HELLO mean a recorded
session cannot be replayed into a new one.

**SIGNED_INPUT** payload: the 24-byte v1 input packet ‖ 8-byte MAC, MAC = first 8 bytes of
HMAC-SHA256(sessionKey, "vs-input-1" ‖ packet). The PC accepts it only if the MAC verifies (constant-time compare) and the
packet's `seq` is newer than the last accepted one in this session (so a recorded packet cannot be played back). The first
verified packet of a pending code turns it into a trusted phone. Over Wi-Fi/UDP only; USB is localhost and Bluetooth is
paired by the OS.

**Policy.** Default: unsigned v1 packets are still accepted, so older phones keep working. With "Require pairing" on, the
PC drops unsigned Wi-Fi input, ignores screenshot requests from unauthenticated sessions, and while a paired phone is
driving it ignores other addresses. A phone that is paired but whose PC went quiet for 1 s falls back to unsigned packets
(unless the PC requires pairing) so control resumes after a PC restart.

Golden vector (secret 01..10, phoneNonce A0..AF, pcNonce B0..BF, packet 00..17):
sessionKey `ce129a9fcb90a944aacea5878c46f0c468c613a7fa0505e20a492fc4ab3ffbb9`, MAC `c4221bf7e3078464`. Checked by
`protocol_test` against a value computed with Java's `javax.crypto`.

Known limits: no PAKE (see Strength above); a phone pairs with one PC at a time; the Linux terminal app has no
code entry UI (`--pair`, `--require-pairing`, `--allow-unpaired`); HMAC-SHA256 is our own portable implementation of the
standard, tested against NIST and RFC 4231 vectors, not an audited library.

### 2.11 Screenshot transfer rules
- Chunks are exactly 1000 bytes (the last one shorter); the chunk count must equal ceil(size / 1000), size at most 20 MB.
  The phone rejects a wrong-length chunk, a repeated SHOT_INFO during a download, and a finished image that does not start
  with FF D8 and end with FF D9.
- The PC paces chunks per transport (Wi-Fi 350/s, USB 1500/s, Bluetooth 100/s) so a screenshot never crowds out controller
  input. Its deadline is a stall timeout (10 s after the last chunk sent), with a 120 s hard cap and at most 30 SHOT_NEED rounds.
- The phone gives up after 8 s without data (120 s total). It asks for missing chunks after 0.4 s of silence. SHOT_NEED with
  count 0 means "done or cancelled" and frees the PC's copy.

### 2.12 Shared test vectors
`protocol/vectors.txt` is the contract between the two implementations: CRC values, framed messages (encode and parse), malformed
and truncated buffers (what `parse` must answer: OK, NEED_MORE or BAD), v1 input packets, and what the phone's encoder must
produce for given inputs. `protocol/make_vectors.py` is a third, independent implementation that writes it. The C++ test
(`pc/tools/protocol_test.cpp`) and the Kotlin test (`android/test/ProtocolVectorsTest.kt`) both read the file in CI; a
protocol change means changing the generator, regenerating the file, and making both sides pass.

### 2.13 Telemetry recordings (`.vsr`, PC only)
Files live in `<config folder>/sessions` (Windows `%APPDATA%\VirtualSteering\sessions`). Nothing is uploaded.
- **Header**: `"VSTR"`, u16 format version (1), u16 record size (96), u32 metadata length, then a small JSON object
  (`app`, `game`, `gameId`, `start`, `startUnixMs`). A newer format version is refused with a clear message.
- **Records** (fixed size, little-endian): `tMs` u32 (milliseconds since the start, from the PC's monotonic clock, NOT an assumed sample rate),
  `valid` u32 (the TelemetryFrame validity mask), session state, gear, flags, position, then the float fields (speed, rpm, max rpm, fuel,
  capacity, engine/oil temperature, 4 tyre temperatures, lap, lap times, throttle, brake, steer, slip, surface, impact). A field whose
  validity bit is clear was not provided by the game: exports leave it empty, it is never shown as zero.
- **End marker** (20 bytes: `"VEND"`, samples, dropped, duration, union of validity masks) written on a clean stop. A recording
  without it (crash, power loss, full disk) is read up to its last whole record and shown as INCOMPLETE. A sample count that
  disagrees with the marker, or timestamps that go backwards, are reported as damage.
- **Recorder**: one worker thread behind a bounded queue (4096 frames). `feed()` only queues; the controller loops never see it. A full
  queue drops the sample and counts it (shown in Studio and saved in the file); a failed write ends the file as incomplete with the
  error shown. Only frames in the driving state are written (menus, pause and replay are skipped). Automatic recording (off by
  default) starts at the first driving frame and ends 10 s after driving stops; a manual recording is never ended by silence;
  everything stops after 6 hours.
- **Library**: Studio > Sessions lists recordings from their header and end marker only (fast with many large files), renames
  (a `.name` file beside the recording), exports CSV (empty cell = not provided), deletes. `session_tool list|info|csv` does the same
  from a script.

### 2.14 Session analyzer (PC only, reads `.vsr` files)
Studio > Analyzer (or "Open in Analyzer" on a recording; `VirtualSteering.exe --analyze=<file.vsr>` opens one at start). The logic is
`pc/src/analysis/Analyzer.*`, pure functions over the recorded samples, tested by `pc/tools/analyzer_test`.
- **Graph**: any series the recording actually contains (a series whose validity bit was never set is greyed out, not drawn as zero).
  Zoom with the wheel, drag to pan, double-click to show everything; the cursor shows the value of every visible series at that sample.
  Each line is scaled to its own range in the visible window; the time axis is real time.
- **Laps** come only from the game's lap counter. A lap is complete when both boundaries were recorded; the first lap of a recording that
  began mid-lap, the lap in progress at the end, and anything after the counter goes backwards are "partial". Laps under 5 s are ignored.
  The lap time is the game's own last-lap value when it agrees with the sample clock within 2 s, otherwise the measured time (marked `*`).
  No lap numbers in the recording means no laps; nothing is invented.
- **Comparison** aligns two laps by distance driven (speed integrated over time, pauses over 1 s not counted), at 200 points. It refuses with
  a stated reason when a lap is partial, speed was not reported for 95 % of a lap, a lap is under 50 m, or the distances differ by more than
  3 %. There is no track position or sector data in the telemetry and none is assumed. Shown: speed, throttle, brake, the running time
  difference, and the three 5 %-of-lap windows where the speeds differ most.
- **Metrics** say how they are calculated (hover a row): time-weighted averages, share of time above thresholds, least-squares temperature slope,
  lap-time spread. A metric whose input was not provided reads "not available".
- **Coach**: rule-based. Each note is an *observation* (a number from the recording) or a *possible recommendation* (something to review);
  it never says earlier or later braking is better. Rules: lap-time spread over 1.5 %, three slower laps in a row, engine temperature over a
  threshold, lap A vs B time difference, same top speed but slower lap, biggest speed difference window, braking and full-throttle share.
- `session_tool synth <out.vsr>` writes a made-up 5.5-lap circuit (metadata says "synthetic") for trying the Analyzer without a game.

### 2.15 Virtual mouse output (shooter mode, PC only)
No protocol change: the packet already carries what a mouse needs. In shooter mode `rudder` / `aimY` are the right-stick aim (the output of the phone's
ShooterAim pipeline: curve, smoothing, flick bank) and `throttle` / `brake` are fire and aim-down-sights. `MouseDriver` (`pc/src/MouseOut.*`, pure, tested
by `pc/tools/mouse_test`) treats the aim stick as a velocity: pixels = deflection x speed x elapsed time, with the sub-pixel remainder carried over, so
it does not depend on the update rate. The 2-D deflection is shaped as one vector (dead zone, curve, acceleration, then the per-axis speeds), so a diagonal
swipe keeps its direction; the pixel speed is capped by `maxRate`; a stall longer than 50 ms is not caught up.
- **Buttons**: fire = left (press at 50 %, release below 30 %), aim = right, and up to three Xbox buttons can be mapped to middle / side 1 / side 2.
- **Safe release**: everything is released when the phone sends neutral (a cancelled touch does this), when the link is lost or stalls (the PC failsafe),
  when the packet is not shooter mode, when the setting is switched off, and at shutdown. A release is sent once; nothing is pressed on cancel.
- **Profile** (`output.mouse` in the profile JSON, off by default): `enabled`, `speedX`, `speedY` (px/s at full deflection), `invertY`, `deadzone`,
  `curve`, `accel`, `smoothingMs`, `maxRate`, `extra: {middle, x1, x2}` (Xbox button names). Missing keys keep their defaults, wrong types are ignored,
  values are clamped, unknown keys are preserved. It is independent of `output.mode`: choose Keyboard or Both if the game should not also see a controller.
- **Backends**: Windows `SendInput` (relative move and button events); Linux a second uinput device "Virtual Steering mouse" (every ioctl and write
  checked; if it cannot be created the Studio logs why and the rest keeps working). The terminal-only Linux app has no profiles and no mouse output.
- **Limits**: injected mouse input is ignored by some games and blocked by some anti-cheat systems; a game running as administrator ignores it unless
  Virtual Steering does too. Windows pointer settings ("Enhance pointer precision") change how far a relative move goes on screen. Not verified in a game.

### 2.16 Custom actions (phone only, no protocol change)
Settings > Customize layout > Custom actions. An action is a button the user makes: name, shape, size, opacity, the modes it appears in, and what it
sends. It sends one or more of the 14 Xbox button bits (several = pressed together); the PC's existing per-profile key map and mouse-button mapping turn
those bits into keys or mouse buttons, so an action can end up as a keyboard or mouse action without a new message. Behaviours: **hold** (bits while the
finger is down), **tap** (one 60 ms pulse when the finger lifts), **toggle** (each lift flips a latch; bits while latched), **long press** (a short tap
sends one target, a press longer than 250-1500 ms sends another; never both). Rules (`CustomActions.kt`, tested with an injected clock):
- A cancelled touch (ACTION_CANCEL, a lift flagged FLAG_CANCELED) fires and flips nothing.
- `releaseAll()` (cancel, window focus lost, detach, relayout, rotation) clears every latch and pulse; a toggle never survives it, and does not come back.
- Actions are stored per game profile and mode (`actions.v1`, JSON, max 24, versioned, entries that send nothing are dropped, unknown versions refused),
  can be copied to the clipboard and pasted back (added next to the existing ones, never replacing).
- They are placed by the saved position and can then be moved, resized, faded and hidden in the layout editor like any other button.
- Limit: an action can only send the 14 Xbox buttons. Targets that are not one of those (an arbitrary key without an Xbox button mapped to it) would need
  a new optional capability; that is not built.

### 2.17 Racing adapters: Assetto Corsa Competizione and iRacing (PC, Windows only)
Both read shared memory that the game publishes; neither has been run against the real game here, only against its documented layout and synthetic memory.
- **Assetto Corsa Competizione** (`acc_shm`, profile "acc", exe `ac2-win64-shipping.exe`) uses the same `acpmf_physics / graphics / static` pages as Assetto Corsa
  and the same adapter. The fields it reads sit at the same offsets in the ACC layout (checked against a reader built from Kunos' ACC shared memory
  documentation v1.8.12: physics up to `abs` at 252, graphics up to `iBestTime` at 148, static `maxRpm` at 412 and `maxFuel` at 416). Not confirmed
  from that source: that ACC numbers gears like AC (0 reverse, 1 neutral, 2 first). ACC's wheel slip is not used (no stated unit).
- **iRacing** (`iracing`, profile "iracing", `iRacingSim64DX11.exe`): `Local\IRSDKMemMapFileName` (`telemetry/IRacing.*`, parser tested on every platform). The
  header, the buffer table (newest = highest tick count, re-checked after the copy) and the 144-byte variable headers follow the layout of the pyirsdk
  reader. Every variable is found BY NAME and accepted only if iRacing declares the expected type and unit (for example `Speed` as float in `m/s`); a
  missing variable, another type or another unit means "not provided". Provided: speed, RPM, gear, throttle / brake / steering (steering = angle divided by
  `SteeringWheelAngleMax`, and only if all three exist), fuel and derived capacity, water and oil temperature, tyre temperature (all four or none), lap,
  lap / last / best time (-1 means none), position, pit limiter, ABS, off-track, collision (from `LatAccel` / `LongAccel`). Not provided: maximum RPM
  (it is only in the session YAML, which is not read), traction-control activity, slip, surface roughness. The variable names and units come from the
  iRacing SDK as known to the author and were not fetched from iRacing; the unit check is what keeps a wrong assumption from becoming a wrong number.
- Hostile or damaged memory is refused: every count, offset and size is range checked before use (fuzz-tested).

### 2.18 Flight telemetry: Microsoft Flight Simulator through SimConnect (PC, Windows only)

- **Adapter** `simconnect` (built-in profile "msfs", `FlightSimulator.exe` / `FlightSimulator2024.exe`, plane mode). The SimConnect calls sit behind an interface
  (`telemetry/SimConnectFlight.*`, portable and tested with a fake SimConnect); the Windows implementation loads `SimConnect.dll` at run time with
  `LoadLibrary`. **The SDK and the DLL are not shipped.** Microsoft's SDK licence (docs.flightsimulator.com, SDK EULA) is silent on whether the SimConnect client library may be
  redistributed, so it is not bundled; it comes with the free MSFS SDK. Search order: the path set in Studio > Profiles (saved in `simconnect_path.txt`; absolute, must be named
  `SimConnect.dll`), the application's folder and the system folders, the `MSFS_SDK` / `MSFS2024_SDK` folders (`\\SimConnect SDK\\lib`), then `C:\\MSFS SDK` and `C:\\MSFS 2024 SDK`
  (the last two are common defaults, not verified). It retries every 2 s, so setting the path takes effect without a restart. Without the DLL Studio says "SimConnect.dll not found"
  and the adapter keeps waiting; it never crashes. **Considered and not done:** writing our own SimConnect network client (a clean-room open-source one exists, node-simconnect, LGPL, but
  it cannot be checked here without the simulator and the SDK EULA restricts reverse engineering) and an FSUIPC WebSocket backend (its licence and protocol could not be checked). SimConnect is asked for the
  user's aircraft every other simulator frame (about 30 Hz) with these variables, each as FLOAT64 in the stated unit: `AIRSPEED INDICATED` (knots),
  `INDICATED ALTITUDE` (feet), `VERTICAL SPEED` (feet per minute), `PLANE HEADING DEGREES MAGNETIC`, `PLANE PITCH DEGREES`, `PLANE BANK DEGREES` (degrees),
  `G FORCE` (gforce), `FLAPS HANDLE PERCENT` and `GEAR HANDLE POSITION` (percent over 100), `GENERAL ENG RPM:1` (rpm), `FUEL TOTAL QUANTITY` (gallons).
  Names, units, the call signatures and the `SIMCONNECT_RECV` layouts follow the MSFS SDK documentation. The numeric values of the SimConnect enums are
  not printed there; the adapter uses declaration order from 0 (`RECV_ID_QUIT` 3, `RECV_ID_SIMOBJECT_DATA` 8, `PERIOD_SIM_FRAME` 3, `DATATYPE_FLOAT64` 4,
  `OBJECT_ID_USER` 0) and reads the data block at byte 40 of the message.
- **Validity.** Every value is checked (finite and physically plausible: for example airspeed 0 to 1500 kt, altitude -2000 to 130000 ft); a value that
  fails stays invalid and shows nothing. SimConnect itself returns 0 for a variable an aircraft does not have, and that cannot be told from a real 0.
- **Pitch and bank sign.** The documentation does not state the sign of `PLANE PITCH DEGREES` and `PLANE BANK DEGREES`. They are widely reported as
  nose-down-positive and left-wing-down-positive; the adapter flips both (`kPitchSign`, `kBankSign`) so the app shows nose-up-positive and
  right-wing-down-positive. **This is unverified against the simulator**: if a dashboard shows them the wrong way round, change those two constants.
- **Frame fields.** `TelemetryFrame` gains `airspeedMps`, `altitudeM`, `vsiMps`, `headingDeg`, `pitchDeg`, `bankDeg`, `gForce`, `flaps`, `gearDown`, with valid
  bits 19 to 27 (`TvAirspeed` ... `TvGearDown`, `TvFlightMask = 0x0FF80000`). Engine 1 rpm and fuel use the existing `TvRpm` / `TvFuel`. There is no
  maximum rpm, no pause or menu detection (the stream simply stops), and speed (`TvSpeed`) is not set because indicated airspeed is not ground speed.
- **Wire (optional, no new capability).** The TELEMETRY payload keeps its 83 bytes. When any flight bit is valid it is followed by a trailer of 37 bytes:
  `u32 bits` (the flight valid bits shifted down by 19), eight `f32` (airspeed m/s, altitude m, vertical speed m/s, heading, pitch, bank, g, flaps 0..1) and
  `u8 gearDown`. The old `valid` word still carries only bits 0 to 15. Older phones ignore trailing bytes; a phone that reads a truncated trailer ignores it.
  Driving games send exactly the old 83 bytes (tested).
- **Phone.** The flight dashboard fields read from the trailer: airspeed (m/s, the speed unit setting converts it), altitude in feet, vertical speed in feet per
  minute, heading, pitch, bank, G, flaps and landing gear. They read "no value" when the game does not report them, never 0.
- **Recording.** A recording now carries 36 more bytes per record (`kRecordSizeWrite` 132; the header holds the size, so older apps that honour it read the
  base 96 bytes and older files load with no flight data). The CSV gains nine flight columns only when the recording has flight data.
- **Status:** tested with a fake SimConnect and synthetic data (decoding, units, signs, reconnecting, quit, refused definitions, message floods, wire layout,
  recording, the phone parser) and the real Windows loader with no simulator installed. **Not tried against the real DLL or the running simulator.**

### 2.19 Voice race engineer (phone only)

- No protocol change: it reads the TELEMETRY frames the phone already receives (`RaceEngineer.kt`, rules; `Speaker.kt`, Android text-to-speech;
  `VoiceEngineerRunner.kt`, a 5 Hz poll on the main looper, so it cannot delay the sender thread). Off by default, per game profile
  (`VoiceStore`, key `voice.v1`). Nothing leaves the phone.
- It speaks only when the frame says the value is valid and the session state is "driving" (never paused, in a menu or in a replay):
  completed lap and lap time, personal best, "x seconds off your best" (at least 0.5 s), low fuel (below a percentage, once, re-armed after a refuel),
  engine temperature above a limit (re-armed 5 degrees below it), position change (stable for 1.5 s; the first value is only learned), pit limiter on and off,
  and high G with flight data. The "best" it compares with is the best lap seen this session; the first lap has nothing to compare with.
- Warnings have a cooldown (default 30 s) and a priority above information: a warning interrupts a running sentence, the rest queues (at most 4,
  a newer line about the same topic replaces the older, the least important are shed first).
- Not done: flight warnings other than high G (the data has altitude above sea level only, so "too low" or "sink rate" would be a guess), spoken
  comparison with a chosen reference lap, a "disable during menus" switch (it is always off there).
- Status: rules and queue tested with synthetic frames. The speech output was not heard on a phone.

### 2.20 Head tracking to OpenTrack

- **Verified format** (OpenTrack wiki "UDP Protocol", source `tracker-udp`): its "UDP over network" input takes 48-byte datagrams of six little-endian
  doubles, `x y z` in centimetres then `yaw pitch roll` in degrees, default port 4242; a datagram with NaN or infinity is dropped as a whole.
- **New optional message** `HEAD_POSE` (type 0x0F, phone to PC): `u8 flags` (bit 0 = tracking valid), `f32 yaw`, `f32 pitch`, `f32 roll` in degrees.
  Capability bit 10 `HEAD_TRACKING`, negotiated in HELLO like the others; an older phone or PC never uses it. About 30 messages a second; when the
  sensor goes quiet for 0.5 s the phone sends one message with the flag cleared and then stays quiet.
- **PC** (`net/OpenTrack.*`): forwards valid poses to `127.0.0.1:<port>` (Studio > Settings > Head tracking; off by default, saved in `headtracking.txt`). It drops non-finite
  values and angles beyond 360 degrees. `x y z` are always 0: a phone cannot measure position. With "require pairing" on, an unpaired phone's poses are ignored.
  When tracking is lost nothing is sent, so OpenTrack keeps its last pose.
- **Phone** (`HeadPoseMath.kt`, `HeadTracker.kt`): its own `TYPE_GAME_ROTATION_VECTOR` listener (independent of steering). The pose is the turn from a "straight ahead" pose
  (first sample, "Straight ahead now" in the settings, or the volume-down key while the controller screen is open), written in the head's own axes for two mounting
  choices (screen facing the way you look, or facing you). Dead zone (subtracted, no step), per-axis sensitivity, real-time smoothing, per-axis invert and limits.
- **Honest limits:** it needs the phone mounted on the head or headset. The positive directions (yaw positive = turn left, pitch positive = up) are the
  right-handed result of the maths and have **not** been checked against OpenTrack and a game; use the invert switches. Not tried with OpenTrack running.

### 2.21 Multi-device cockpit (Wi-Fi)

- Off by default (Studio > Settings > Multi-device cockpit, saved in `devices.txt`). Off = exactly the single-phone behaviour (the last phone to talk takes over).
- On: every Wi-Fi phone gets ONE role by its identity (the pairing key when paired, else name and address): **Main** (everything, rumble, screenshots; only one at a time, a second
  Main waits and is shown as waiting until the first has been quiet for 3 s), **Button panel** (only the ticked buttons, ORed into the main phone's buttons and released
  250 ms after it goes quiet or at once when it is dropped; it never touches sticks, pedals or tap recovery), **Dashboard** (telemetry; its input is ignored),
  **Head tracking** (poses only), or none (it connects, is shown, and does nothing).
- Per-device state: each phone has its own session, so one disconnecting releases only what it held. A phone that is quiet for 3 s is dropped; "Disconnect" drops it and ignores its
  address for 10 s. At most 4 phones. With "require pairing" unsigned phones are refused as before; strangers can no longer take over a driving phone because a new device has no role.
- A phone's own app is unchanged: a panel or dashboard phone still shows its normal controls (hide what you do not need in the layout editor, or open the dashboard).
  USB and Bluetooth stay single-phone. Phone info and heartbeat statistics in Studio come from the Main phone only.
- Status: routing, roles, conflicts, panel release, kicks and limits tested with synthetic datagrams. Not run with two real phones.

### 2.22 Custom vibration patterns (phone only)

- No protocol change: the PC keeps sending pattern numbers 1 to 6; the phone swaps the waveform for an event (`CustomHaptics.kt`, `HapticDialogs.kt`; `HapticPlan.install`).
  A pattern is up to 24 segments (5 to 2000 ms, strength 0 to 100, 0 = pause), at most 3 s long and with at least one non-zero segment. Up to 24 patterns; saved in `haptics.v1`
  (global). Pattern 0 (the game's own rumble) cannot be replaced. One-shot behaviour (gear shift, collision play once) stays tied to the event.
- Android controls only duration and amplitude: there is no frequency control, and a phone without amplitude control plays every non-zero segment at full strength (the editor says which).
  Waveforms are stored as the same alternating off/on lists the built-ins use, so they play correctly on both kinds of phone.
- Status: model, conversion and planner tested; the editor was built and runs on the phone build but I have not felt a custom pattern during a game.

### 2.23 Community presets

- Catalogue `presets/catalogue.json` and preset files under `presets/community/` in this repository, listed and checked by `CommunityPresets.kt`; downloaded by `CommunityDialogs.kt`
  only from `https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/...json` (no redirects, no other host, no query), at most 256 KB for the catalogue and 32 KB per preset.
- A preset is the existing local preset JSON (`schemaVersion` 1). Every number is checked against the app's own limits and refused, not clamped; button ids must exist for the preset's mode; unknown fields are dropped and
  shown in the preview; a download can never mark itself built-in. It is read as data only and never applied automatically. Install makes an ordinary local preset (the user can edit or delete it);
  Update keeps the same local preset; Remove deletes it. Offline the last catalogue is shown. No account, no ratings, no download counts.
- The catalogue is **empty**: there are no community presets yet (`presets/README.md` explains how to add one).

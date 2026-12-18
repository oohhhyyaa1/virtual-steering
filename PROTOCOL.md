# Virtual Steering protocol (v1)

All numbers little-endian. The phone sends one **24-byte packet** about 120 times per second.

| Offset | Type | Field | Range / meaning |
|---|---|---|---|
| 0 | u16 | magic | `0x5356` (bytes `'V' 'S'`) |
| 2 | u8 | version | `1` |
| 3 | u8 | mode | `0` car, `1` plane, `2` shooter (older PCs read it like car mode) |
| 4 | u16 | seq | increments per packet, wraps |
| 6 | i16 | steer / roll | -32767 .. 32767, positive = turn/roll right |
| 8 | i16 | pitch | -32767 .. 32767, positive = phone top tilted away (yoke pushed forward, nose down) |
| 10 | i16 | rudder | -32767 .. 32767 |
| 12 | u16 | throttle | 0 .. 65535 |
| 14 | u16 | brake | 0 .. 65535 |
| 16 | u32 | buttons | bit mask, see below |
| 20 | i16 | aimY | shooter: look up/down, otherwise 0 |
| 22 | u16 | presses | since 1.3.4: one bit per button (bit 14 = LT, 15 = RT, shooter only) that flips with every press; 0 from older phones. If a bit flipped but no press was received, the packets of a tap were lost and the PC plays the tap back. Parity misses two complete taps between two received packets, so v2 phones also send exact per-button counters (PRESS_COUNTS, SPEC-v2.md 2.9) and the PC then ignores the parity |

## Buttons → Xbox 360
| Bit | Xbox | Car | Plane |
|---|---|---|---|
| 0 | A | handbrake | wheel brakes |
| 1 | B | | trim down |
| 2 | X | | landing gear |
| 3 | Y | look back | trim up |
| 4 | LB | gear down | |
| 5 | RB | gear up | |
| 6 | Back | | |
| 7 | Start | pause | pause |
| 8 | D-Up | | flaps up |
| 9 | D-Down | | flaps down |
| 10 | D-Left | | |
| 11 | D-Right | | |
| 12 | L-Thumb | horn | |
| 13 | R-Thumb | | |

## Axes → Xbox 360
steer/roll → left stick X · pitch → left stick Y · rudder → right stick X · throttle → RT · brake → LT

## Transports (port 28777)
- **Wi-Fi**: UDP datagrams to `PC_IP:28777`, one packet per datagram.
  Discovery: phone broadcasts ASCII `VS_DISCOVER` to `255.255.255.255:28778`; PC replies `VS_HERE|<hostname>` to the sender.
- **USB**: phone connects TCP to `127.0.0.1:28777` (PC runs `adb reverse tcp:28777 tcp:28777`). Packets streamed back-to-back.
- **Bluetooth**: RFCOMM, SPP UUID `00001101-0000-1000-8000-00805F9B34FB`. Packets streamed back-to-back.

On streams, the receiver resyncs on the magic bytes if it gets misaligned.

## PC → phone feedback (8 bytes, ~25 per second)
Sent back on the same link (UDP: to the address the phone's packets came from), right after a packet arrives.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u16 | magic | `0x4656` (bytes `'V' 'F'`) |
| 2 | u8 | largeMotor | game rumble, heavy motor, 0..255 |
| 3 | u8 | smallMotor | game rumble, light motor, 0..255 |
| 4 | u16 | echoSeq | `seq` of the newest packet the PC received; the phone times the round trip ("ping") |
| 6 | u16 | reserved | 0 |

Only the link that is currently live gets feedback. Stream links resync on the magic bytes.

## Failsafe
Based on the time since the last valid packet (the window is 300 ms, 700 ms over Wi-Fi; "fast" is 250 ms or the window if shorter):
- **Buttons, car gas, shooter triggers**: released after the fast time. The plane's throttle lever is held.
- **Shooter movement and aim**: eased to center from the fast time over 150 ms.
- **Wheel, roll, plane throttle, brake**: held for the full window (a weak-Wi-Fi stall must not let go of the wheel), then eased to center over 150 ms.
- Everything is neutral after the window plus 150 ms.

Packets whose `seq` is older than the last one (within half the wrap range) are dropped.

## Protocol v2 and security
v2 messages (`'V' 'M'` frames: feedback with patterns, telemetry, profiles, heartbeat with latency percentiles, screenshots,
key names, exact tap counters, pairing) are specified in `SPEC-v2.md` and checked by the shared vectors in
`protocol/vectors.txt`. The v1 packet above never changes. With phone pairing (SPEC-v2.md 2.10) a Wi-Fi phone sends the same
24 bytes signed (SIGNED_INPUT); the PC can be set to refuse unsigned Wi-Fi input. USB (localhost) and Bluetooth (paired by the OS) need no pairing.

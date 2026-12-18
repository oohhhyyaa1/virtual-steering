# Performance baseline

Rule: measure first, change only what the numbers justify. Everything here can be re-run.

## PC hot paths: `perf_bench`

```
cmake --build build --config Release --target perf_bench
build/Release/perf_bench
```

Baseline on the development PC (Windows 11, Release build, one run; numbers vary a little between runs):

| What | Cost | Called |
|---|---|---|
| `InputState::snapshot()` | ~0.3 µs | 250× per second (output loop) |
| `InputState::submit()` | ~0.25 µs | once per input packet (~120/s) |
| `v1 decode()` | ~5 ns | per input packet |
| `Session::outgoing()` (v1 phone) | ~0.1 µs | per input packet |
| `ImpactDetector::update()` | ~0.2 µs | per telemetry frame |
| v2 `frame()` / `parse()`, 64-byte payload | ~3 µs | feedback 25-100/s, telemetry 30/s |

Reading: every hot path is well under 0.01% of one core at real rates. Nothing here needs optimizing. The v2 CRC is a
bitwise loop (about 3 µs for 64 bytes); a lookup table would be faster, but at ~150 messages per second the saving is
noise, so it was left alone (the wire format is compatibility-critical).

### Lock contention (the one real finding)

The output loop reads `snapshot()` while network threads call `submit()` on the same mutex. With a sender going as fast as
it can, the mutex went straight back to the writer and the output loop waited: p99 about 1.5 ms, worst case 5 ms, i.e.
a full output period of 4 ms lost. A hostile or broken sender on the LAN could do this on purpose.

Fix: if the lock is busy, `snapshot()` returns the previous snapshot (at most 20 ms old) instead of waiting. Measured
afterwards with the same flood: p99 0.3-0.6 ms; with a normal 1 kHz sender the worst wait is about 0.2-0.5 ms; with no
writer at all the machine's own scheduling noise is 0.1-0.15 ms. Worst-case outliers in a single run (1-5 ms) remain
and look like OS scheduling, not the lock: run it several times before drawing conclusions.

## Live loop timing

- **PC:** Studio > Diagnostics shows the output loop: passes per second, 99th-percentile gap, worst gap, work per pass.
  `LoopProbe` (`pc/src/LoopProbe.h`) is lock-free and allocation-free in the loop. Expect ~200+ Hz and work under 0.1 ms.
  (Windows `Sleep(4)` with the 1 ms timer gives 200-250 Hz, not an exact 250.)
- **Phone:** the sender thread is measured the same way. Steering Lab (car/plane settings) shows `Sender … Hz · gap 99% …`,
  and every 10 s a line goes to logcat: `adb logcat -s VSPerf`. Expected: ~120 Hz on Wi-Fi/USB (60 Hz when the link is weak,
  ~60 on Bluetooth), gap p99 within a few ms of the period.

## Not measured yet (needs a live session)

Sensor sampling rate per device (shown in the Steering Lab already), rendering frame rate, main-thread stalls, GC
frequency, battery and temperature over a long session, ViGEm update time, telemetry adapter CPU. On the phone, allocations
in the sender loop are tiny (a 24-byte packet and an 8-int array per pass, about 9 KB/s) and were not changed without data.

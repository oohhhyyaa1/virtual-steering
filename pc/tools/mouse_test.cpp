// Tests for the virtual mouse driver: the aim stick becomes relative movement, the triggers become buttons, and nothing stays pressed.
#include "MouseOut.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace vs;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

struct Fake : MouseSink {
    long long x = 0, y = 0; int moves = 0;
    bool down[kMouseButtons] = {}; int downEvents[kMouseButtons] = {}, upEvents[kMouseButtons] = {};
    void move(int dx, int dy) override { x += dx; y += dy; ++moves; }
    void button(int id, bool d) override { down[id] = d; (d ? downEvents : upEvents)[id]++; }
};

static Packet shooter(float aimX = 0, float aimY = 0, float fire = 0, float ads = 0, uint32_t buttons = 0) {
    Packet p = neutralPacket(); p.mode = 2;
    p.rudder = static_cast<int16_t>(aimX * 32767); p.aimY = static_cast<int16_t>(aimY * 32767);
    p.throttle = static_cast<uint16_t>(fire * 65535); p.brake = static_cast<uint16_t>(ads * 65535); p.buttons = buttons;
    return p;
}
static MouseSettings cfg() { MouseSettings s; s.enabled = true; s.speedX = s.speedY = 1000; s.deadzone = 0; return s; }

// Runs `seconds` of simulated time at `hz` with a constant packet; the clock is ours, never the system's.
static uint64_t run(MouseDriver& d, Fake& f, const Packet& p, const MouseSettings& s, double seconds, double hz, uint64_t t0, bool live = true) {
    const uint64_t step = static_cast<uint64_t>(1e9 / hz); uint64_t t = t0;
    for (int i = 0, n = static_cast<int>(seconds * hz); i < n; ++i) { t += step; d.update(p, s, live, t, f); }
    return t;
}

int main() {
    // off by default: an upgrade changes nothing
    { MouseSettings def; CHECK(!def.enabled); MouseDriver d; Fake f; run(d, f, shooter(1, 1, 1, 1), def, 0.5, 250, 0); CHECK(f.moves == 0 && !f.down[MbLeft] && f.downEvents[MbLeft] == 0); }
    // only shooter packets are used
    { MouseDriver d; Fake f; Packet p = shooter(1, 1, 1, 1); p.mode = 0; run(d, f, p, cfg(), 0.5, 250, 0); CHECK(f.moves == 0 && f.downEvents[MbLeft] == 0); }

    // movement = deflection * speed * time, and the same at any update rate
    for (double hz : {60.0, 120.0, 250.0, 1000.0}) {
        MouseDriver d; Fake f; run(d, f, shooter(0.5f, 0), cfg(), 1.0, hz, 1'000'000);
        // the first call only sets the time base, so up to one step of movement is not counted
        CHECK(f.x <= 500 && f.x >= 500 - static_cast<long long>(std::ceil(500.0 / hz)) - 1); CHECK(f.y == 0);
    }
    // direction: aim up (positive aimY, like a gamepad stick) moves the mouse up (negative y); invert flips it
    { MouseDriver d; Fake f; run(d, f, shooter(0, 0.5f), cfg(), 1.0, 250, 0); CHECK(f.y < -480 && f.x == 0); }
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.invertY = true; run(d, f, shooter(0, 0.5f), s, 1.0, 250, 0); CHECK(f.y > 480); }
    { MouseDriver d; Fake f; run(d, f, shooter(-0.5f, 0), cfg(), 1.0, 250, 0); CHECK(f.x < -480); }
    // independent X / Y speed
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.speedX = 2000; s.speedY = 500; run(d, f, shooter(0.5f, 0.5f), s, 1.0, 250, 0);
      double ratio = double(f.x) / double(-f.y); CHECK(ratio > 3.7 && ratio < 4.3); }
    // a diagonal swipe keeps its direction through dead zone, curve and acceleration (the magnitude is shaped, not each axis)
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.deadzone = 0.1f; s.curve = 2.f; s.accel = 1.f; run(d, f, shooter(0.6f, 0.3f), s, 1.0, 250, 0);
      CHECK(f.x > 0 && f.y < 0); double ratio = double(f.x) / double(-f.y); CHECK(ratio > 1.9 && ratio < 2.1); }
    // dead zone
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.deadzone = 0.05f; run(d, f, shooter(0.03f, 0.03f), s, 1.0, 250, 0); CHECK(f.moves == 0); }
    // curve: at half deflection a curve of 2 gives a quarter of the linear speed
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.curve = 2.f; run(d, f, shooter(0.5f, 0), s, 1.0, 250, 0); CHECK(std::llabs(f.x - 250) <= 3); }
    // acceleration adds speed at full deflection only
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.accel = 1.f; run(d, f, shooter(1, 0), s, 1.0, 250, 0); CHECK(f.x <= 2000 && f.x >= 2000 - 8 - 1); }
    // the maximum speed is a hard cap
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.speedX = 10000; s.maxRate = 2000; run(d, f, shooter(1, 0), s, 1.0, 250, 0); CHECK(f.x <= 2000 && f.x >= 2000 - 8 - 1); }
    // smoothing: after one time constant a step reaches about 63 %; with none it is immediate
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.smoothingMs = 100; run(d, f, shooter(1, 0), s, 0.1, 1000, 0);
      CHECK(f.x >= 33 && f.x <= 40); }                                // integral of (1 - e^(-t/tau)) over one tau = tau / e = 36.8 px (not the 100 px of no smoothing)
    { MouseDriver d; Fake f; MouseSettings s = cfg(); run(d, f, shooter(1, 0), s, 0.1, 1000, 0); CHECK(std::llabs(f.x - 100) <= 2); }
    // after a stall the movement does not jump: a 2 s gap counts as 50 ms
    { MouseDriver d; Fake f; MouseSettings s = cfg(); d.update(shooter(1, 0), s, true, 1'000'000'000ull, f); d.update(shooter(1, 0), s, true, 3'000'000'000ull, f); CHECK(f.x <= 51 && f.x >= 49); }
    // fractional pixels are carried, not lost: 1 px/s at 250 Hz still moves one pixel every second
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.speedX = 100; run(d, f, shooter(0.2f, 0), s, 10.0, 250, 0); CHECK(std::llabs(f.x - 200) <= 2); }
    // stopping: no input after a swipe means no further movement
    { MouseDriver d; Fake f; uint64_t t = run(d, f, shooter(1, 0), cfg(), 0.3, 250, 0); long long at = f.x; run(d, f, shooter(0, 0), cfg(), 0.5, 250, t); CHECK(f.x == at); }

    // buttons: fire = left, ADS = right, with hysteresis
    { MouseDriver d; Fake f; MouseSettings s = cfg(); uint64_t t = 0;
      t = run(d, f, shooter(0, 0, 0.49f, 0), s, 0.05, 250, t); CHECK(!f.down[MbLeft]);               // below the press threshold
      t = run(d, f, shooter(0, 0, 1.f, 0), s, 0.05, 250, t); CHECK(f.down[MbLeft] && f.downEvents[MbLeft] == 1);
      t = run(d, f, shooter(0, 0, 0.4f, 0), s, 0.05, 250, t); CHECK(f.down[MbLeft] && f.downEvents[MbLeft] == 1);   // stays held above the release threshold
      t = run(d, f, shooter(0, 0, 0.2f, 0), s, 0.05, 250, t); CHECK(!f.down[MbLeft] && f.upEvents[MbLeft] == 1);
      t = run(d, f, shooter(0, 0, 0, 1.f), s, 0.05, 250, t); CHECK(f.down[MbRight] && !f.down[MbLeft]);
      t = run(d, f, shooter(0, 0, 1.f, 1.f), s, 0.05, 250, t); CHECK(f.down[MbRight] && f.down[MbLeft]); }
    // extra buttons: configured Xbox buttons press the middle / side buttons; unconfigured ones do nothing
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.extra[0] = BtnRB; s.extra[2] = BtnLB; uint64_t t = 0;
      t = run(d, f, shooter(0, 0, 0, 0, BtnRB), s, 0.05, 250, t); CHECK(f.down[MbMiddle] && !f.down[MbX1] && !f.down[MbX2]);
      t = run(d, f, shooter(0, 0, 0, 0, BtnA | BtnY), s, 0.05, 250, t); CHECK(!f.down[MbMiddle]);
      t = run(d, f, shooter(0, 0, 0, 0, BtnLB), s, 0.05, 250, t); CHECK(f.down[MbX2] && !f.down[MbMiddle]); }

    // safety: a cancelled touch (the phone sends neutral), a lost link, a mode change and the settings being turned off all release everything
    { MouseDriver d; Fake f; MouseSettings s = cfg(); s.extra[1] = BtnX; uint64_t t = run(d, f, shooter(1, 0, 1, 1, BtnX), s, 0.1, 250, 0);
      CHECK(f.down[MbLeft] && f.down[MbRight] && f.down[MbX1]);
      t = run(d, f, shooter(0, 0, 0, 0), s, 0.02, 250, t); CHECK(!f.down[MbLeft] && !f.down[MbRight] && !f.down[MbX1] && !d.anyDown()); }
    { MouseDriver d; Fake f; MouseSettings s = cfg(); uint64_t t = run(d, f, shooter(1, 1, 1, 1), s, 0.1, 250, 0);
      long long x = f.x; int ups = f.upEvents[MbLeft];
      t = run(d, f, shooter(1, 1, 1, 1), s, 0.1, 250, t, /*live=*/false);
      CHECK(!f.down[MbLeft] && !f.down[MbRight] && f.x == x && f.upEvents[MbLeft] == ups + 1); }       // released once, no movement, no repeat
    { MouseDriver d; Fake f; MouseSettings s = cfg(); uint64_t t = run(d, f, shooter(0, 0, 1, 0), s, 0.1, 250, 0); Packet car = shooter(0, 0, 1, 0); car.mode = 0; run(d, f, car, s, 0.05, 250, t); CHECK(!f.down[MbLeft]); }
    { MouseDriver d; Fake f; MouseSettings s = cfg(); uint64_t t = run(d, f, shooter(0, 0, 1, 1), s, 0.1, 250, 0); s.enabled = false; run(d, f, shooter(0, 0, 1, 1), s, 0.05, 250, t); CHECK(!f.down[MbLeft] && !f.down[MbRight]); }
    { MouseDriver d; Fake f; run(d, f, shooter(0, 0, 1, 1), cfg(), 0.1, 250, 0); d.releaseAll(f); CHECK(!d.anyDown() && !f.down[MbLeft] && !f.down[MbRight]); d.releaseAll(f); }

    // settings are always brought into range, NaN and absurd values included
    { MouseSettings s; s.speedX = NAN; s.speedY = 1e12f; s.deadzone = -3; s.curve = 99; s.accel = NAN; s.smoothingMs = 1e9f; s.maxRate = 0; s.extra[0] = 0xFFFFFFFFu;
      MouseSettings c = MouseSettings::clamped(s); CHECK(c.speedX == 1200.f && c.speedY == 20000.f && c.deadzone == 0.f && c.curve == 4.f && c.accel == 0.f && c.smoothingMs == 500.f && c.maxRate == 100.f && c.extra[0] == 0x3FFF);
      MouseDriver d; Fake f; MouseSettings bad = cfg(); bad.speedX = NAN; bad.deadzone = NAN; run(d, f, shooter(1, 0), bad, 0.2, 250, 0); CHECK(std::isfinite(double(f.x))); }
    // button names round trip
    { for (int i = 0; i < kXboxButtonCount; ++i) CHECK(xboxButtonBit(kXboxButtonNames[i]) == (1u << i) && xboxButtonName(1u << i) == kXboxButtonNames[i]);
      CHECK(xboxButtonBit("") == 0 && xboxButtonBit("nope") == 0 && xboxButtonName(0) == "" && xboxButtonName(3) == ""); }
    // the config box hands over changes to the reader
    { MouseConfig box; MouseSettings a = cfg(); a.speedX = 777; box.set(a); CHECK(box.poll().speedX == 777.f && box.poll().enabled); a.speedX = 333; box.set(a); CHECK(box.poll().speedX == 333.f); }

    std::printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}

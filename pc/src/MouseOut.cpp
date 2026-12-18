#include "MouseOut.h"

#include <algorithm>
#include <cmath>

namespace vs {

const char* const kXboxButtonNames[kXboxButtonCount] = {"A", "B", "X", "Y", "LB", "RB", "Back", "Start", "DUp", "DDown", "DLeft", "DRight", "LThumb", "RThumb"};
uint32_t xboxButtonBit(const std::string& name) {
    for (int i = 0; i < kXboxButtonCount; ++i) if (name == kXboxButtonNames[i]) return 1u << i;
    return 0;
}
std::string xboxButtonName(uint32_t bit) {
    for (int i = 0; i < kXboxButtonCount; ++i) if (bit == (1u << i)) return kXboxButtonNames[i];
    return "";
}

MouseSettings MouseSettings::clamped(MouseSettings s) {
    auto fin = [](float v, float lo, float hi, float def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
    s.speedX = fin(s.speedX, 50.f, 20000.f, 1200.f);
    s.speedY = fin(s.speedY, 50.f, 20000.f, 1200.f);
    s.deadzone = fin(s.deadzone, 0.f, 0.5f, 0.04f);
    s.curve = fin(s.curve, 0.5f, 4.f, 1.f);
    s.accel = fin(s.accel, 0.f, 4.f, 0.f);
    s.smoothingMs = fin(s.smoothingMs, 0.f, 500.f, 0.f);
    s.maxRate = fin(s.maxRate, 100.f, 30000.f, 6000.f);
    constexpr uint32_t kAll = 0x3FFF;   // the 14 Xbox button bits
    for (auto& e : s.extra) e &= kAll;
    return s;
}

void MouseDriver::setButton(MouseSink& sink, int id, bool down) {
    if (down_[id] == down) return;
    down_[id] = down;
    sink.button(id, down);
}

void MouseDriver::releaseAll(MouseSink& sink) {
    for (int i = 0; i < kMouseButtons; ++i) setButton(sink, i, false);
    fx_ = fy_ = 0; remX_ = remY_ = 0; haveLast_ = false;
}

void MouseDriver::update(const Packet& p, const MouseSettings& cfg, bool live, uint64_t nowNs, MouseSink& sink) {
    if (!live || !cfg.enabled || p.mode != static_cast<uint8_t>(Mode::Shooter)) {
        if (anyDown() || haveLast_) releaseAll(sink);
        return;
    }
    const MouseSettings s = MouseSettings::clamped(cfg);

    // Buttons: fire and aim are the triggers, with hysteresis so a trigger hovering around the threshold does not chatter.
    const float fire = p.throttle / 65535.0f, ads = p.brake / 65535.0f;
    setButton(sink, MbLeft, down_[MbLeft] ? fire > 0.30f : fire >= 0.50f);
    setButton(sink, MbRight, down_[MbRight] ? ads > 0.30f : ads >= 0.50f);
    for (int i = 0; i < 3; ++i) setButton(sink, MbMiddle + i, s.extra[i] != 0 && (p.buttons & s.extra[i]) != 0);

    // Movement
    double dt = 0;
    if (haveLast_ && nowNs > lastNs_) dt = static_cast<double>(nowNs - lastNs_) / 1e9;
    lastNs_ = nowNs; haveLast_ = true;
    if (dt <= 0) return;
    if (dt > 0.05) dt = 0.05;   // after a stall do not catch up with a burst of movement

    float x = std::clamp(p.rudder / 32767.0f, -1.f, 1.f);
    float y = std::clamp(p.aimY / 32767.0f, -1.f, 1.f);
    if (s.invertY) y = -y;
    // Sign convention: the packet's aimY is "stick up = look up" (the right stick Y as a gamepad reports it); a mouse's +Y moves down.
    y = -y;

    if (s.smoothingMs > 0.f) {
        const float a = 1.f - std::exp(-static_cast<float>(dt) * 1000.f / s.smoothingMs);
        fx_ += (x - fx_) * a; fy_ += (y - fy_) * a;
        x = fx_; y = fy_;
    } else { fx_ = x; fy_ = y; }

    // Shape the MAGNITUDE of the 2-D deflection, not each axis, so a diagonal swipe keeps its direction.
    const float mag = std::sqrt(x * x + y * y);
    float shaped = 0.f;
    if (mag > s.deadzone) {
        float n = std::min(1.f, (mag - s.deadzone) / (1.f - s.deadzone));
        shaped = std::pow(n, s.curve) * (1.f + s.accel * n);
    }
    double vx = 0, vy = 0;                      // pixels per second
    if (mag > 1e-6f && shaped > 0.f) { vx = x / mag * shaped * s.speedX; vy = y / mag * shaped * s.speedY; }
    const double rate = std::hypot(vx, vy);
    if (rate > s.maxRate) { vx *= s.maxRate / rate; vy *= s.maxRate / rate; }

    remX_ += vx * dt; remY_ += vy * dt;
    const int dx = static_cast<int>(std::trunc(remX_)), dy = static_cast<int>(std::trunc(remY_));
    remX_ -= dx; remY_ -= dy;
    if (dx || dy) sink.move(dx, dy);
}

} // namespace vs

#pragma once
// Virtual mouse output for shooter mode (SPEC-v2.md 2.15). The phone already sends the aim as a right-stick deflection (Packet.rudder = X,
// Packet.aimY = Y; it is the output of the phone's ShooterAim pipeline: curve, smoothing, flick bank), and fire / aim-down-sights as the two
// triggers. A mouse wants relative movement, so the stick is treated as a velocity: pixels = deflection * speed * elapsed time. No
// protocol change is needed. MouseDriver is pure (no OS calls, no clock): the caller passes the time and a sink, so it is tested directly.
#include "Protocol.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace vs {

struct MouseSettings {
    bool enabled = false;          // off by default: an upgrade changes nothing
    float speedX = 1200.f;         // pixels per second at full deflection (before the curve)
    float speedY = 1200.f;
    bool invertY = false;
    float deadzone = 0.04f;        // fraction of full deflection ignored
    float curve = 1.0f;            // 1 = linear; >1 = finer control near the centre
    float accel = 0.0f;            // extra gain at full deflection: gain = 1 + accel * magnitude (0 = none)
    float smoothingMs = 0.f;       // time constant of the smoothing filter, 0 = off
    float maxRate = 6000.f;        // cap on the pixel speed (px/s), whatever the other settings say
    uint32_t extra[3] = {0, 0, 0}; // Xbox button bits (Button enum) that press the middle / side-1 / side-2 mouse buttons, 0 = none
    static MouseSettings clamped(MouseSettings s);   // brings every field into a sane range (used when loading a profile)
};

// Names of the 14 Xbox button bits (Button enum order), used by profiles and the Studio.
constexpr int kXboxButtonCount = 14;
extern const char* const kXboxButtonNames[kXboxButtonCount];
uint32_t xboxButtonBit(const std::string& name);   // 0 for "" / unknown
std::string xboxButtonName(uint32_t bit);          // "" for 0 or more than one bit

enum MouseButtonId : int { MbLeft = 0, MbRight = 1, MbMiddle = 2, MbX1 = 3, MbX2 = 4, kMouseButtons = 5 };

class MouseSink {
public:
    virtual ~MouseSink() = default;
    virtual void move(int dx, int dy) = 0;                 // relative, in pixels (counts)
    virtual void button(int id, bool down) = 0;            // MouseButtonId
};

class MouseDriver {
public:
    // Call ~250x/s from the output loop. live=false (link lost, shutting down) or a non-shooter packet releases everything and stops.
    void update(const Packet& p, const MouseSettings& s, bool live, uint64_t nowNs, MouseSink& sink);
    void releaseAll(MouseSink& sink);
    bool anyDown() const { for (bool d : down_) if (d) return true; return false; }

private:
    void setButton(MouseSink& sink, int id, bool down);
    bool down_[kMouseButtons] = {};
    uint64_t lastNs_ = 0;
    bool haveLast_ = false;
    float fx_ = 0, fy_ = 0;        // smoothed deflection
    double remX_ = 0, remY_ = 0;   // sub-pixel remainder carried to the next call
};

// Settings shared between the UI (writer) and the output loop (reader). The output loop never waits on a lock in steady state:
// it re-reads the settings only when the generation counter moved.
class MouseConfig {
public:
    void set(const MouseSettings& s) { std::lock_guard<std::mutex> l(mu_); s_ = MouseSettings::clamped(s); gen_.fetch_add(1); }
    const MouseSettings& poll() {   // single reader
        const uint32_t g = gen_.load();
        if (g != seen_) { std::lock_guard<std::mutex> l(mu_); cached_ = s_; seen_ = g; }
        return cached_;
    }
private:
    std::mutex mu_;
    MouseSettings s_, cached_;
    std::atomic<uint32_t> gen_{0};
    uint32_t seen_ = 0xFFFFFFFFu;
};

// The operating system's mouse, or null with `err` set when it cannot be created (Windows: never; Linux: /dev/uinput not writable).
std::unique_ptr<MouseSink> makeSystemMouse(std::string* err);

} // namespace vs

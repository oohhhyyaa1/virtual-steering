#pragma once
// Force Feedback 2.0: mixes the game's own rumble with effects generated from telemetry into one phone vibration
// level. It is haptics (phone vibration), not steering torque.
#include "telemetry/Telemetry.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

namespace vs {

enum Effect { FxRpm, FxAbs, FxKerb, FxCollision, FxSlip, FxOffroad, FxShift, FxCount };
const char* effectName(int fx);
const char* effectKey(int fx);          // JSON key
uint32_t effectNeeds(int fx);           // telemetry fields the effect uses (to show "not available for this game")

struct EffectCfg { bool enabled = true; float strength = 0.5f; float threshold = 0.f; };

struct FfbConfig {
    float master = 1.f;
    bool nativeOn = true;
    float native = 1.f;
    std::array<EffectCfg, FxCount> fx{{
        {true, 0.4f, 0.85f},   // rpm: starts at 85% of max rpm
        {true, 0.8f, 0.f},     // abs
        {true, 0.7f, 0.1f},    // kerb / rough surface
        {true, 1.0f, 1.5f},    // collision: g jump
        {false, 0.5f, 0.15f},  // wheel slip (needs slip data)
        {true, 0.5f, 0.f},     // off-road
        {true, 0.6f, 0.f},     // gear shift pulse
    }};
};

// FEEDBACK2 `pattern` byte: how the phone should play the intensity.
enum HapticPattern : uint8_t { kPatSteady = 0, kPatPulses = 1, kPatBuzz = 2, kPatClick = 3, kPatImpact = 4, kPatRough = 5, kPatSlip = 6 };

class ForceFeedback {
public:
    void setConfig(const FfbConfig& c);
    FfbConfig config();
    // Called by the network thread that is about to send feedback. pattern: see HapticPattern.
    uint8_t mix(uint8_t nativeLarge, uint8_t nativeSmall, const TelemetryFrame* t, uint8_t& pattern);
    void test(int fx);                 // play one effect for ~0.6 s
    float level(int fx) const { return levels_[fx]; }   // last output per effect (0..1), for the Studio meters
    float nativeLevel() const { return nativeOut_; }
    float mixedLevel() const { return mixedOut_; }

private:
    using Clock = std::chrono::steady_clock;
    std::mutex mu_;
    FfbConfig cfg_;
    int8_t lastGear_ = 0;
    Clock::time_point shiftUntil_{}, crashUntil_{}, testUntil_{};
    float crashLevel_ = 0;
    int testFx_ = -1;
    std::array<std::atomic<float>, FxCount> levels_{};
    std::atomic<float> nativeOut_{0}, mixedOut_{0};
};

} // namespace vs

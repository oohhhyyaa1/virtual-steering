#include "feedback/ForceFeedback.h"

#include <algorithm>
#include <cmath>

namespace vs {

const char* effectName(int fx) {
    static const char* n[] = {"Engine RPM", "ABS", "Kerbs / road texture", "Collisions", "Wheel slip", "Off-road", "Gear shift"};
    return fx >= 0 && fx < FxCount ? n[fx] : "";
}
const char* effectKey(int fx) {
    static const char* n[] = {"rpm", "abs", "kerb", "collision", "slip", "offroad", "shift"};
    return fx >= 0 && fx < FxCount ? n[fx] : "";
}
uint32_t effectNeeds(int fx) {
    switch (fx) {
    case FxRpm: return TvRpm | TvMaxRpm;
    case FxAbs: return TvFlags;
    case FxKerb: return TvSurface;
    case FxCollision: return TvImpact;
    case FxSlip: return TvSlip;            // Forza only so far
    case FxOffroad: return TvFlags;
    case FxShift: return TvGear;
    }
    return 0;
}

void ForceFeedback::setConfig(const FfbConfig& c) { std::lock_guard lock(mu_); cfg_ = c; }
FfbConfig ForceFeedback::config() { std::lock_guard lock(mu_); return cfg_; }

void ForceFeedback::test(int fx) {
    std::lock_guard lock(mu_);
    testFx_ = fx;
    testUntil_ = Clock::now() + std::chrono::milliseconds(600);
}

uint8_t ForceFeedback::mix(uint8_t large, uint8_t small, const TelemetryFrame* t, uint8_t& pattern) {
    std::lock_guard lock(mu_);
    auto now = Clock::now();
    std::array<float, FxCount> e{};
    pattern = 0;
    auto on = [&](int fx) { return cfg_.fx[fx].enabled; };
    auto& c = cfg_.fx;

    if (t && t->sessionState == SsDriving) {
        if (on(FxRpm) && (t->valid & TvRpm) && (t->valid & TvMaxRpm) && t->maxRpm > 0) {
            float r = t->rpm / t->maxRpm;
            if (r > c[FxRpm].threshold)
                e[FxRpm] = std::min(1.f, (r - c[FxRpm].threshold) / std::max(0.01f, 1.f - c[FxRpm].threshold));
        }
        if (on(FxAbs) && (t->flags & TfAbs)) e[FxAbs] = 1.f;
        if (on(FxKerb) && (t->valid & TvSurface) && t->surfaceRumble > c[FxKerb].threshold) e[FxKerb] = t->surfaceRumble;
        if (on(FxCollision) && (t->valid & TvImpact) && t->impactG > c[FxCollision].threshold) {
            crashLevel_ = std::min(1.f, t->impactG / (c[FxCollision].threshold * 3.f));
            crashUntil_ = now + std::chrono::milliseconds(250);
        }
        if (now < crashUntil_) e[FxCollision] = crashLevel_;
        // Combined slip: 1.0 is the limit of grip. The threshold is how far PAST the limit the effect starts (default 0.15),
        // so normal hard cornering below the limit stays quiet. Full strength 0.45 further on.
        if (on(FxSlip) && (t->valid & TvSlip) && t->slip > 1.f + c[FxSlip].threshold)
            e[FxSlip] = std::min(1.f, (t->slip - 1.f - c[FxSlip].threshold) / 0.45f + 0.15f);
        if (on(FxOffroad) && (t->flags & TfOffTrack) && t->speedMps > 2) e[FxOffroad] = std::min(1.f, 0.4f + t->speedMps / 60.f);
        if (on(FxShift) && (t->valid & TvGear)) {
            if (t->gear != lastGear_) { shiftUntil_ = now + std::chrono::milliseconds(110); lastGear_ = t->gear; }
            if (now < shiftUntil_) e[FxShift] = 1.f;
        }
    }
    if (testFx_ >= 0 && now < testUntil_) e[testFx_] = 1.f; else testFx_ = -1;

    // Combine: soft sum, so several small effects add up without instantly clipping.
    float rest = 1.f;
    for (int i = 0; i < FxCount; ++i) {
        float v = e[i] * c[i].strength;
        levels_[i] = v;
        rest *= 1.f - std::clamp(v, 0.f, 1.f);
    }
    float effects = 1.f - rest;
    float native = cfg_.nativeOn ? std::max(large, static_cast<uint8_t>(small * 7 / 10)) / 255.f * cfg_.native : 0.f;
    nativeOut_ = native;
    float out = std::clamp(std::max(native, effects) * cfg_.master, 0.f, 1.f);
    mixedOut_ = out;

    // The loudest "story" wins, so the phone plays one clear envelope instead of a smear (priority: crash > ABS > shift >
    // surface > engine). Phones that predate patterns 3..5 play any unknown pattern as a plain steady vibration.
    if (e[FxCollision] > 0) pattern = kPatImpact;             // one short, hard hit
    else if (e[FxAbs] > 0) pattern = kPatPulses;              // repeated sharp pulses
    else if (e[FxShift] > 0) pattern = kPatClick;             // a brief click
    else if (e[FxSlip] > 0) pattern = kPatSlip;               // rhythmic swell while the tyres slide
    else if (e[FxKerb] > 0 || e[FxOffroad] > 0) pattern = kPatRough;   // irregular rough buzz
    else if (e[FxRpm] > 0) pattern = kPatBuzz;                // engine buzz that follows the strength
    return static_cast<uint8_t>(out * 255.f + 0.5f);
}

} // namespace vs

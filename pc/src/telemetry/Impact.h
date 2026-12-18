#pragma once
// Collision detection from acceleration samples, independent of how often a game sends data.
//
// The old code took |g_now - g_previous| per sample: the result depended on the sample rate (a hit spread over three
// 250 Hz samples looked a third as hard as the same hit at 60 Hz), and OutGauge assumed a fixed 60 Hz. Here a hit is a
// large change in acceleration inside a short TIME window: braking and cornering build up over hundreds of milliseconds
// and never qualify; a crash changes by several g within a few tens of milliseconds.
#include <algorithm>
#include <cmath>

namespace vs {

class ImpactDetector {
public:
    static constexpr double kWindow = 0.060;     // seconds looked back
    static constexpr double kMinRate = 40.0;     // g per second: slower changes are driving, not a hit
    static constexpr double kMinStep = 0.5;      // g: smaller jolts are road noise
    static constexpr double kMinDt = 0.002;      // samples closer than this are a duplicated datagram: ignored
    static constexpr double kGap = 0.25;         // a pause longer than this (menu, pause, new session) restarts the history

    // Acceleration in g, two axes (lateral / longitudinal) at time `t` seconds. Returns the size of a hit in g, else 0.
    // decelOnly: count only a sudden DROP of longitudinal acceleration (az). Used for speed-only sources, where stopping at
    // the end of normal braking would otherwise look like a hit (acceleration jumps from -2 g back to 0).
    float update(double t, float ax, float az, bool decelOnly = false) {
        if (n_ > 0) {
            const Sample& last = buf_[(head_ + n_ - 1) % kCap];
            if (t - last.t < kMinDt) return 0.f;
            if (t - last.t > kGap) n_ = 0;
        }
        double best = 0;
        for (int i = 0; i < n_; ++i) {
            const Sample& s = buf_[(head_ + i) % kCap];
            const double dt = t - s.t;
            if (dt > kWindow) continue;
            const double d = decelOnly ? std::max(0.0, s.az - az) : std::hypot(double(ax) - s.ax, double(az) - s.az);
            if (d >= kMinStep && d / dt >= kMinRate) best = std::max(best, d);
        }
        push(t, ax, az);
        return static_cast<float>(best);
    }

    // Speed-only sources (OutGauge): longitudinal acceleration from the speed change. Speed drops are real braking too,
    // which is why only a sudden jump in that acceleration counts.
    float updateSpeed(double t, float speedMps) {
        float out = 0.f;
        if (haveSpeed_ && t - lastSpeedT_ >= kMinDt && t - lastSpeedT_ <= kGap) {
            const float a = static_cast<float>((speedMps - lastSpeed_) / (t - lastSpeedT_) / 9.81);   // g, + = speeding up
            out = update(t, 0.f, a, true);
        } else if (haveSpeed_ && t - lastSpeedT_ > kGap) n_ = 0;
        if (!haveSpeed_ || t - lastSpeedT_ >= kMinDt) { lastSpeed_ = speedMps; lastSpeedT_ = t; haveSpeed_ = true; }
        return out;
    }

    void reset() { n_ = 0; haveSpeed_ = false; }

private:
    struct Sample { double t, ax, az; };
    static constexpr int kCap = 64;
    void push(double t, float ax, float az) {
        if (n_ == kCap) { head_ = (head_ + 1) % kCap; --n_; }
        buf_[(head_ + n_) % kCap] = {t, ax, az};
        ++n_;
        while (n_ > 0 && t - buf_[head_].t > kWindow) { head_ = (head_ + 1) % kCap; --n_; }   // drop what is out of the window
    }
    Sample buf_[kCap];
    int head_ = 0, n_ = 0;
    bool haveSpeed_ = false;
    double lastSpeedT_ = 0;
    float lastSpeed_ = 0;
};

} // namespace vs

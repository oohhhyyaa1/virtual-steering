#pragma once
// Measures a real-time loop without disturbing it: how often it runs, how even the period is, how long one pass takes.
// One writer thread calls begin() / end() around each pass; any thread may read stats(). No locks, no allocation after the
// first second (the sample buffers are reserved), and the publish step runs once a second.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

namespace vs {

struct LoopStats {
    float hz = 0;              // passes per second
    float periodP99Ms = 0;     // 99th percentile of the time between two passes
    float periodMaxMs = 0;
    float workMeanMs = 0;      // time inside one pass
    float workMaxMs = 0;
};

class LoopProbe {
public:
    LoopProbe() { period_.reserve(1024); work_.reserve(1024); }

    void begin() {
        const auto now = Clock::now();
        if (haveLast_) push(period_, ms(now - lastBegin_));
        lastBegin_ = now; haveLast_ = true;
        beginAt_ = now;
    }
    void end() {
        const auto now = Clock::now();
        push(work_, ms(now - beginAt_));
        if (now - windowStart_ >= std::chrono::seconds(1)) publish(now);
    }

    LoopStats stats() const {
        LoopStats s;
        s.hz = hz_; s.periodP99Ms = p99_; s.periodMaxMs = pmax_; s.workMeanMs = wmean_; s.workMaxMs = wmax_;
        return s;
    }

private:
    using Clock = std::chrono::steady_clock;
    static float ms(Clock::duration d) { return std::chrono::duration<float, std::milli>(d).count(); }
    static void push(std::vector<float>& v, float x) { if (v.size() < v.capacity()) v.push_back(x); }   // never reallocates

    void publish(Clock::time_point now) {
        const float secs = std::chrono::duration<float>(now - windowStart_).count();
        hz_ = secs > 0 ? static_cast<float>(work_.size()) / secs : 0.f;
        if (!period_.empty()) {
            const size_t k = std::min(period_.size() - 1, static_cast<size_t>(period_.size() * 0.99));
            std::nth_element(period_.begin(), period_.begin() + k, period_.end());
            p99_ = period_[k];
            pmax_ = *std::max_element(period_.begin(), period_.end());
        }
        if (!work_.empty()) {
            float sum = 0, mx = 0;
            for (float w : work_) { sum += w; mx = std::max(mx, w); }
            wmean_ = sum / static_cast<float>(work_.size()); wmax_ = mx;
        }
        period_.clear(); work_.clear();
        windowStart_ = now;
    }

    std::vector<float> period_, work_;
    Clock::time_point lastBegin_{}, beginAt_{}, windowStart_ = Clock::now();
    bool haveLast_ = false;
    std::atomic<float> hz_{0}, p99_{0}, pmax_{0}, wmean_{0}, wmax_{0};
};

} // namespace vs

#include "analysis/Analyzer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>

namespace vs::analysis {
namespace {

constexpr uint32_t kMinLapMs = 5000;
constexpr uint32_t kMaxGapMs = 1000;   // a pause in the data longer than this is not integrated as driving

bool has(const Sample& s, uint32_t bit) { return (s.f.valid & bit) == bit; }
std::string fmt(const char* f, double v) { char b[64]; std::snprintf(b, sizeof b, f, v); return b; }
double kmh(double mps) { return mps * 3.6; }

// Seconds between sample i and i+1 (0 when the gap is a pause).
double dt(const std::vector<Sample>& s, size_t i) {
    if (i + 1 >= s.size()) return 0;
    uint32_t d = s[i + 1].tMs - s[i].tMs;
    return d > kMaxGapMs ? 0.0 : d / 1000.0;
}

std::vector<double> cumulativeDistance(const std::vector<Sample>& s, size_t i0, size_t i1, bool& known) {
    std::vector<double> d(i1 - i0, 0.0); known = true; size_t bad = 0;
    for (size_t i = i0; i < i1; ++i) {
        if (!has(s[i], TvSpeed)) ++bad;
        if (i + 1 < i1) d[i + 1 - i0] = d[i - i0] + (has(s[i], TvSpeed) ? s[i].f.speedMps * dt(s, i) : 0.0);
    }
    known = (i1 - i0) >= 2 && bad * 20 <= (i1 - i0);   // speed valid in at least 95% of the samples
    return d;
}

} // namespace

std::string lapTimeText(uint32_t ms) { char b[24]; std::snprintf(b, sizeof b, "%u:%02u.%03u", ms / 60000, (ms / 1000) % 60, ms % 1000); return b; }

std::vector<Lap> findLaps(const std::vector<Sample>& s) {
    std::vector<Lap> out;
    if (s.size() < 2) return out;
    size_t start = 0; int cur = -1; bool firstSeen = false; bool startedAtBoundary = false;
    auto close = [&](size_t endIdx, bool boundaryEnd) {
        if (endIdx <= start + 1) return;
        Lap l; l.number = cur; l.startMs = s[start].tMs; l.endMs = s[endIdx].tMs; l.i0 = start; l.i1 = endIdx;
        if (l.endMs - l.startMs < kMinLapMs) return;
        l.complete = startedAtBoundary && boundaryEnd;
        l.timeMs = l.endMs - l.startMs;
        if (boundaryEnd && has(s[endIdx], TvLastLap) && s[endIdx].f.lastLapMs > 0) {   // the game's own time, if it agrees with the clock
            int64_t g = s[endIdx].f.lastLapMs, c = l.timeMs;
            if (std::llabs(g - c) <= 2000) { l.timeMs = static_cast<uint32_t>(g); l.timeFromGame = true; }
        }
        bool known = false; auto dist = cumulativeDistance(s, l.i0, l.i1, known);
        l.speedKnown = known; l.distanceM = known ? dist.back() : 0;
        out.push_back(l);
    };
    for (size_t i = 0; i < s.size(); ++i) {
        if (!has(s[i], TvLap)) continue;
        int lap = s[i].f.lap;
        if (!firstSeen) { firstSeen = true; cur = lap; start = i; startedAtBoundary = false; continue; }
        if (lap != cur) {
            if (lap > cur) { close(i, true); startedAtBoundary = true; }   // the counter moved forward: a lap boundary
            else { if (i > start) close(i, false); startedAtBoundary = false; }   // it went back (session restart): not a whole lap
            cur = lap; start = i;
        }
    }
    // The lap in progress when the recording ended is partial.
    if (firstSeen) { size_t end = s.size() - 1; if (end > start) close(end, false); }
    return out;
}

std::vector<Metric> metrics(const std::vector<Sample>& s, size_t i0, size_t i1, const std::vector<Lap>& laps) {
    std::vector<Metric> m;
    i1 = std::min(i1, s.size());
    auto add = [&](const char* name, bool ok, const std::string& v, const char* how) { m.push_back({name, ok ? v : "not available", how, ok}); };
    if (i1 <= i0 + 1) { add("Samples", true, "0", "Number of recorded samples in the selection."); return m; }
    double total = 0, tSpeed = 0, dSpeed = 0, maxSpeed = 0, tRpm = 0, dRpm = 0, maxRpm = 0, tIn = 0, dThr = 0, tThr = 0, tFull = 0, tBrk = 0, tBoth = 0;
    std::map<int, double> gearT; double tGear = 0;
    for (size_t i = i0; i + 1 < i1; ++i) {
        double d = dt(s, i); const TelemetryFrame& f = s[i].f;
        total += d;
        if (has(s[i], TvSpeed)) { tSpeed += d; dSpeed += f.speedMps * d; maxSpeed = std::max<double>(maxSpeed, f.speedMps); }
        if (has(s[i], TvRpm)) { tRpm += d; dRpm += f.rpm * d; maxRpm = std::max<double>(maxRpm, f.rpm); }
        if (has(s[i], TvInputs)) { tIn += d; dThr += f.throttle * d; if (f.throttle > 0.05f) tThr += d; if (f.throttle >= 0.95f) tFull += d; if (f.brake > 0.05f) tBrk += d; if (f.throttle > 0.05f && f.brake > 0.05f) tBoth += d; }
        if (has(s[i], TvGear)) { tGear += d; gearT[f.gear] += d; }
    }
    add("Samples", true, std::to_string(i1 - i0), "Number of recorded samples in the selection.");
    add("Duration", total > 0, fmt("%.0f s", total), "Time from the first to the last sample, ignoring pauses of more than one second in the data.");
    add("Average speed", tSpeed > 0, fmt("%.1f km/h", kmh(dSpeed / std::max(tSpeed, 1e-9))), "Speed averaged over time (each sample weighted by how long it lasted), only where the game reported speed.");
    add("Maximum speed", tSpeed > 0, fmt("%.1f km/h", kmh(maxSpeed)), "Highest reported speed in the selection.");
    add("Average RPM", tRpm > 0, fmt("%.0f", dRpm / std::max(tRpm, 1e-9)), "RPM averaged over time.");
    add("Maximum RPM", tRpm > 0, fmt("%.0f", maxRpm), "Highest reported RPM.");
    add("Throttle used", tIn > 0, fmt("%.0f %%", 100 * tThr / std::max(tIn, 1e-9)), "Share of time with the throttle pressed more than 5%.");
    add("Full throttle", tIn > 0, fmt("%.0f %%", 100 * tFull / std::max(tIn, 1e-9)), "Share of time with the throttle at 95% or more (the time spent accelerating flat out).");
    add("Average throttle", tIn > 0, fmt("%.0f %%", 100 * dThr / std::max(tIn, 1e-9)), "Throttle position averaged over time.");
    add("Braking", tIn > 0, fmt("%.0f %%", 100 * tBrk / std::max(tIn, 1e-9)), "Share of time with the brake pressed more than 5%.");
    add("Throttle and brake together", tIn > 0, fmt("%.1f %%", 100 * tBoth / std::max(tIn, 1e-9)), "Share of time with both pedals above 5%.");
    if (tGear > 0) { std::string g; for (auto& [gear, t] : gearT) { if (!g.empty()) g += "  "; g += (gear < 0 ? "R" : gear == 0 ? "N" : std::to_string(gear)) + ":" + fmt("%.0f%%", 100 * t / tGear); } add("Gear usage", true, g, "Share of time spent in each gear."); }
    else add("Gear usage", false, "", "Share of time spent in each gear.");
    // Temperature trend: least-squares slope of the temperature over time.
    auto slope = [&](bool useOil, bool& ok) {
        double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0; uint32_t bit = useOil ? TvOilTemp : TvEngineTemp;
        for (size_t i = i0; i < i1; ++i) if (has(s[i], bit)) { double x = s[i].tMs / 60000.0, y = useOil ? s[i].f.oilTempC : s[i].f.engineTempC; ++n; sx += x; sy += y; sxx += x * x; sxy += x * y; }
        ok = n >= 10 && (n * sxx - sx * sx) > 1e-9; return ok ? (n * sxy - sx * sy) / (n * sxx - sx * sx) : 0.0;
    };
    bool ok = false; double sl = slope(false, ok); add("Engine temperature trend", ok, fmt("%+.1f °C per minute", sl), "Slope of a straight line fitted to the engine / water temperature over time.");
    sl = slope(true, ok); add("Oil temperature trend", ok, fmt("%+.1f °C per minute", sl), "Slope of a straight line fitted to the oil temperature over time.");
    // Laps inside the selection
    std::vector<uint32_t> times; int whole = 0;
    for (const Lap& l : laps) if (l.complete && l.i0 >= i0 && l.i1 <= i1) { ++whole; times.push_back(l.timeMs); }
    add("Completed laps", !laps.empty(), std::to_string(whole), "Laps whose start and end were both recorded (found from the game's lap counter).");
    if (times.size() >= 2) {
        double mean = std::accumulate(times.begin(), times.end(), 0.0) / times.size(), var = 0; for (auto t : times) var += (t - mean) * (t - mean);
        double sd = std::sqrt(var / times.size());
        add("Lap time consistency", true, fmt("%.2f s spread (", sd / 1000.0) + fmt("%.1f %% of the average lap)", 100 * sd / mean), "Standard deviation of the completed lap times, and that as a share of their average. Lower is more consistent.");
        add("Best lap", true, lapTimeText(*std::min_element(times.begin(), times.end())), "Fastest completed lap in the selection.");
    } else { add("Lap time consistency", false, "", "Needs at least two completed laps."); }
    return m;
}

Comparison compareLaps(const std::vector<Sample>& s, const Lap& a, const Lap& b) {
    Comparison c;
    auto fail = [&](const std::string& why) { c.comparable = false; c.reason = why; return c; };
    if (!a.complete || !b.complete) return fail("Both laps must be complete (start and end recorded).");
    if (!a.speedKnown || !b.speedKnown) return fail("The game did not report speed for enough of these laps, so they cannot be aligned along the track.");
    if (a.i1 - a.i0 < 20 || b.i1 - b.i0 < 20) return fail("Too few samples in one of the laps.");
    c.distA = a.distanceM; c.distB = b.distanceM;
    if (c.distA < 50 || c.distB < 50) return fail("The laps are too short to compare.");
    c.distDiffPct = 100.0 * std::fabs(c.distA - c.distB) / std::max(c.distA, c.distB);
    if (c.distDiffPct > 3.0) return fail("The laps cover different distances (" + fmt("%.1f", c.distDiffPct) + " % apart), so they are probably not on the same track or line.");
    c.lapDeltaMs = static_cast<int64_t>(b.timeMs) - static_cast<int64_t>(a.timeMs);
    bool ka, kb; auto da = cumulativeDistance(s, a.i0, a.i1, ka); auto db = cumulativeDistance(s, b.i0, b.i1, kb);
    const int N = Comparison::N;
    bool thr = true, brk = true, rpm = true, gear = true;
    for (size_t i = a.i0; i < a.i1; ++i) { thr &= has(s[i], TvInputs); rpm &= has(s[i], TvRpm); gear &= has(s[i], TvGear); }
    for (size_t i = b.i0; i < b.i1; ++i) { thr &= has(s[i], TvInputs); rpm &= has(s[i], TvRpm); gear &= has(s[i], TvGear); }
    brk = thr;
    struct At { double speed, thr, brk, rpm, t; int gear; };
    auto sampleAt = [&](const Lap& l, const std::vector<double>& d, double frac) {
        double target = frac * d.back();
        size_t k = std::upper_bound(d.begin(), d.end(), target) - d.begin();    // first index with d > target
        size_t hi = std::min(std::max<size_t>(k, 1), d.size() - 1), lo = hi - 1;
        double span = d[hi] - d[lo], w = span > 1e-9 ? (target - d[lo]) / span : 0.0; w = std::clamp(w, 0.0, 1.0);
        const Sample& A = s[l.i0 + lo]; const Sample& B = s[l.i0 + hi];
        auto mix = [&](double x, double y) { return x + (y - x) * w; };
        return At{mix(A.f.speedMps, B.f.speedMps), mix(A.f.throttle, B.f.throttle), mix(A.f.brake, B.f.brake), mix(A.f.rpm, B.f.rpm), mix(A.tMs, B.tMs) - l.startMs, w < 0.5 ? A.f.gear : B.f.gear};
    };
    c.deltaS.resize(N);
    c.speedA.resize(N); c.speedB.resize(N);
    if (thr) { c.throttleA.resize(N); c.throttleB.resize(N); c.brakeA.resize(N); c.brakeB.resize(N); }
    if (rpm) { c.rpmA.resize(N); c.rpmB.resize(N); }
    if (gear) { c.gearA.resize(N); c.gearB.resize(N); }
    for (int i = 0; i < N; ++i) {
        double f = static_cast<double>(i) / (N - 1);
        At x = sampleAt(a, da, f), y = sampleAt(b, db, f);
        c.speedA[i] = static_cast<float>(kmh(x.speed)); c.speedB[i] = static_cast<float>(kmh(y.speed));
        if (thr) { c.throttleA[i] = static_cast<float>(x.thr); c.throttleB[i] = static_cast<float>(y.thr); c.brakeA[i] = static_cast<float>(x.brk); c.brakeB[i] = static_cast<float>(y.brk); }
        if (rpm) { c.rpmA[i] = static_cast<float>(x.rpm); c.rpmB[i] = static_cast<float>(y.rpm); }
        if (gear) { c.gearA[i] = x.gear; c.gearB[i] = y.gear; }
        c.deltaS[i] = static_cast<float>((y.t - x.t) / 1000.0);
    }
    // Hotspots: 5%-of-lap windows ranked by how far B's speed is from A's; the time lost or gained inside the window is reported too.
    const int W = N / 20;
    struct Win { int from; float diff, growth; };
    std::vector<Win> wins;
    for (int i = 0; i + W < N; i += W) {
        double sum = 0; for (int k = i; k < i + W; ++k) sum += c.speedB[k] - c.speedA[k];
        wins.push_back({i, static_cast<float>(sum / W), c.deltaS[i + W] - c.deltaS[i]});
    }
    std::sort(wins.begin(), wins.end(), [](const Win& p, const Win& q) { return std::fabs(p.diff) > std::fabs(q.diff); });
    for (size_t k = 0; k < wins.size() && k < 3; ++k)
        c.hotspots.push_back({static_cast<float>(wins[k].from) / (N - 1), static_cast<float>(wins[k].from + W) / (N - 1), wins[k].diff, wins[k].growth});
    c.comparable = true;
    return c;
}

std::vector<Note> coach(const std::vector<Sample>& s, const std::vector<Lap>& laps, int lapA, int lapB, float tempWarnC) {
    std::vector<Note> n;
    auto obs = [&](const std::string& t) { n.push_back({false, t}); };
    auto rec = [&](const std::string& t) { n.push_back({true, t}); };
    std::vector<const Lap*> whole; for (const Lap& l : laps) if (l.complete) whole.push_back(&l);
    // consistency across the session
    if (whole.size() >= 3) {
        double mean = 0; for (auto* l : whole) mean += l->timeMs; mean /= whole.size();
        double var = 0; for (auto* l : whole) var += (l->timeMs - mean) * (l->timeMs - mean);
        double pct = 100 * std::sqrt(var / whole.size()) / mean;
        if (pct > 1.5) { obs("Lap times vary by " + fmt("%.1f", pct) + " % of the average lap across " + std::to_string(whole.size()) + " completed laps."); rec("If you want steadier laps, compare your fastest and slowest lap to see where they differ."); }
        else obs("Lap times are consistent: they vary by " + fmt("%.1f", pct) + " % of the average lap across " + std::to_string(whole.size()) + " laps.");
        size_t k = whole.size();
        if (whole[k - 1]->timeMs > whole[k - 2]->timeMs && whole[k - 2]->timeMs > whole[k - 3]->timeMs)
            obs("Your last three completed laps each got slower (" + lapTimeText(whole[k - 3]->timeMs) + ", " + lapTimeText(whole[k - 2]->timeMs) + ", " + lapTimeText(whole[k - 1]->timeMs) + ").");
    } else if (!laps.empty()) obs("Fewer than three completed laps were recorded, so lap-to-lap consistency cannot be judged yet.");
    // engine temperature
    { double above = 0, total = 0; double peak = -1e9; bool any = false;
      for (size_t i = 0; i + 1 < s.size(); ++i) if (has(s[i], TvEngineTemp)) { any = true; double d = dt(s, i); total += d; peak = std::max<double>(peak, s[i].f.engineTempC); if (s[i].f.engineTempC > tempWarnC) above += d; }
      if (any && above > 0) obs("The engine / water temperature was above " + fmt("%.0f", tempWarnC) + " °C for " + fmt("%.0f", above) + " s of " + fmt("%.0f", total) + " s (peak " + fmt("%.0f", peak) + " °C).");
      else if (!any) obs("No engine temperature was reported, so no temperature observation is possible."); }
    // lap comparison
    const Lap* A = nullptr; const Lap* B = nullptr;
    for (const Lap& l : laps) { if (l.number == lapA) A = &l; if (l.number == lapB) B = &l; }
    if (A && B && A != B) {
        Comparison c = compareLaps(s, *A, *B);
        if (!c.comparable) { obs("Lap " + std::to_string(lapA) + " and lap " + std::to_string(lapB) + " cannot be compared: " + c.reason); }
        else {
            double d = c.lapDeltaMs / 1000.0;
            obs("Lap " + std::to_string(lapB) + " (" + lapTimeText(B->timeMs) + ") was " + fmt("%.3f", std::fabs(d)) + " s " + (d >= 0 ? "slower" : "faster") + " than lap " + std::to_string(lapA) + " (" + lapTimeText(A->timeMs) + ").");
            double ma = *std::max_element(c.speedA.begin(), c.speedA.end()), mb = *std::max_element(c.speedB.begin(), c.speedB.end());
            if (std::fabs(ma - mb) / std::max(ma, mb) < 0.02 && std::fabs(d) > 0.2) { obs("The top speed was about the same (" + fmt("%.0f", ma) + " vs " + fmt("%.0f", mb) + " km/h), so the time difference was not made at top speed."); }
            if (!c.hotspots.empty()) {
                const auto& h = c.hotspots[0];
                obs("The biggest speed difference is " + fmt("%.0f", std::fabs(h.speedDiffKmh)) + " km/h (" + (h.speedDiffKmh < 0 ? "lower" : "higher") + " on lap " + std::to_string(lapB) + ") between " + fmt("%.0f", h.from * 100) + " % and " + fmt("%.0f", h.to * 100) + " % of the lap.");
                rec("Review what you did between " + fmt("%.0f", h.from * 100) + " % and " + fmt("%.0f", h.to * 100) + " % of the lap on both laps.");
            }
            if (!c.brakeA.empty()) {
                double ba = 0, bb = 0, ta = 0, tb = 0; for (int i = 0; i < Comparison::N; ++i) { ba += c.brakeA[i] > 0.05f; bb += c.brakeB[i] > 0.05f; ta += c.throttleA[i] >= 0.95f; tb += c.throttleB[i] >= 0.95f; }
                ba = 100 * ba / Comparison::N; bb = 100 * bb / Comparison::N; ta = 100 * ta / Comparison::N; tb = 100 * tb / Comparison::N;
                if (std::fabs(ba - bb) >= 3) obs("You were braking for " + fmt("%.0f", bb) + " % of lap " + std::to_string(lapB) + " against " + fmt("%.0f", ba) + " % of lap " + std::to_string(lapA) + " (share of the distance).");
                if (std::fabs(ta - tb) >= 3) obs("Full throttle covered " + fmt("%.0f", tb) + " % of lap " + std::to_string(lapB) + " against " + fmt("%.0f", ta) + " % of lap " + std::to_string(lapA) + ".");
                if (std::fabs(ba - bb) >= 3 || std::fabs(ta - tb) >= 3) rec("Check the braking points and where you get back to full throttle; more braking or less full throttle is not automatically better, it depends on the corner.");
            }
        }
    } else if (laps.size() >= 2 && (lapA != lapB) && (!A || !B)) obs("Select two laps to compare them.");
    if (n.empty()) obs("There is not enough recorded data for an observation yet.");
    return n;
}

} // namespace vs::analysis

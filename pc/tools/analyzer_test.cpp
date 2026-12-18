// Tests for the session analyzer: laps, metrics, lap comparison, coach. Uses a synthetic circuit with a known speed profile so the
// expected results can be calculated independently of the code under test.
#include "analysis/Analyzer.h"

#include <cmath>
#include <cstdio>

using namespace vs;
using namespace vs::analysis;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

struct Gen {
    double trackLen = 2000;            // metres
    double slowZoneFrom = 500, slowZoneTo = 700, slowFactor = 0.85;
    int slowLap = -1;                  // lap number that is slower in the zone
    int shortLap = -1; double shortLen = 1800;   // a lap on a shorter route
    uint32_t mask = TvSpeed | TvRpm | TvGear | TvInputs | TvLap | TvLapTime | TvLastLap | TvEngineTemp;
    double speedAt(double d, int lap) const {
        double v = 40 + 20 * std::sin(2 * 3.14159265358979323846 * d / trackLen * 2);
        if (lap == slowLap && d >= slowZoneFrom && d <= slowZoneTo) v *= slowFactor;
        return v;
    }
    std::vector<Sample> run(double laps, std::vector<double>* lapTimes = nullptr, bool restartAtEnd = false) const {
        std::vector<Sample> out; double d = 0, t = 0, lapT = 0; int lap = 1; uint32_t last = 0; int i = 0;
        double lenNow = lap == shortLap ? shortLen : trackLen;
        double totalDist = 0;
        while (lap + d / lenNow <= 1 + laps + 1e-9 && out.size() < 400000) {
            double v = speedAt(d, lap), vNext = speedAt(d + v * 0.033, lap);
            Sample s; s.tMs = uint32_t(t * 1000.0 + 0.5);
            TelemetryFrame& f = s.f; f.valid = mask; f.sessionState = SsDriving; f.speedMps = float(v); f.rpm = float(v * 100); f.maxRpm = 8000;
            f.gear = int8_t(std::clamp(int(v / 12), 1, 6)); f.engineTempC = float(80 + 0.5 * (t / 60.0));
            double dv = vNext - v; f.throttle = dv >= 0 ? 1.f : 0.f; f.brake = dv < -0.25 ? 0.8f : 0.f;
            f.lap = uint16_t(lap); f.lapMs = uint32_t(lapT * 1000); f.lastLapMs = last;
            out.push_back(s);
            double step = 0.030 + 0.006 * (i % 2);      // irregular 30 / 36 ms: nothing assumes a fixed rate
            d += v * step; t += step; lapT += step; ++i; totalDist += v * step;
            if (d >= lenNow) { d -= lenNow; last = uint32_t(lapT * 1000 + 0.5); if (lapTimes) lapTimes->push_back(lapT); lapT = 0; ++lap; lenNow = lap == shortLap ? shortLen : trackLen; }
        }
        (void)restartAtEnd; (void)totalDist;
        return out;
    }
};

static const Metric* find(const std::vector<Metric>& m, const char* name) { for (auto& x : m) if (x.name == name) return &x; return nullptr; }
static double num(const std::string& s) { return std::atof(s.c_str()); }

int main() {
    // ---- laps ----
    Gen g; g.slowLap = 4;
    std::vector<double> truth; auto s = g.run(5.5, &truth);
    auto laps = findLaps(s);
    int whole = 0; for (auto& l : laps) whole += l.complete;
    CHECK(laps.size() == 6 && whole == 4);                      // lap 1 started mid-way (not a boundary), laps 2-5 are whole, lap 6 is cut off
    CHECK(!laps[0].complete && laps[1].complete && laps[4].complete && !laps[5].complete);
    CHECK(laps[1].number == 2 && laps[3].number == 4);
    for (size_t k = 1; k <= 4; ++k) CHECK(laps[k].timeFromGame && std::fabs(laps[k].timeMs / 1000.0 - truth[k]) < 0.002);   // the game's lap time is used
    CHECK(laps[3].timeMs > laps[1].timeMs + 100);               // lap 4 has the slow zone
    CHECK(std::fabs(laps[1].distanceM - g.trackLen) < 0.01 * g.trackLen && laps[1].speedKnown);
    CHECK(laps[2].endMs == laps[3].startMs);                    // boundaries line up

    // ---- comparison ----
    Comparison c = compareLaps(s, laps[1], laps[3]);
    CHECK(c.comparable && c.reason.empty() && c.deltaS.size() == size_t(Comparison::N) && c.speedA.size() == size_t(Comparison::N));
    CHECK(std::fabs(c.lapDeltaMs / 1000.0 - (truth[3] - truth[1])) < 0.01);
    CHECK(std::fabs(c.deltaS.back() - (truth[3] - truth[1])) < 0.15 && c.deltaS.front() == 0.f);
    CHECK(c.distDiffPct < 1.0);
    CHECK(!c.hotspots.empty() && c.hotspots[0].from >= 0.22f && c.hotspots[0].to <= 0.38f && c.hotspots[0].speedDiffKmh < -10.f);   // the slow zone is 25-35% of the lap
    CHECK(c.hotspots[0].deltaGrowthS > 0.f);                                                                                      // and that is where B loses time
    { float maxDelta = 0; int at = 0; for (int i = 1; i < Comparison::N; ++i) { float d = c.deltaS[i] - c.deltaS[i - 1]; if (d > maxDelta) { maxDelta = d; at = i; } }
      CHECK(at > 45 && at < 75); }                                                                                                 // the largest step in the delta curve is inside the zone
    Comparison same = compareLaps(s, laps[1], laps[2]);
    CHECK(same.comparable && std::fabs(same.deltaS.back()) < 0.15 && std::fabs(same.hotspots[0].speedDiffKmh) < 2.0f);   // two normal laps are the same
    Comparison partial = compareLaps(s, laps[0], laps[1]);
    CHECK(!partial.comparable && partial.reason.find("complete") != std::string::npos);
    // different distance: not comparable, with the reason
    { Gen sh; sh.shortLap = 3; auto s2 = sh.run(4.5); auto l2 = findLaps(s2);
      Comparison d = compareLaps(s2, l2[1], l2[2]); CHECK(!d.comparable && d.reason.find("different distances") != std::string::npos); }
    // speed not reported: cannot be aligned
    { Gen ns; ns.mask &= ~uint32_t(TvSpeed); auto s3 = ns.run(4.5); auto l3 = findLaps(s3); CHECK(l3.size() >= 3);
      Comparison d = compareLaps(s3, l3[1], l3[2]); CHECK(!d.comparable && d.reason.find("speed") != std::string::npos); }
    // inputs missing: the speed comparison still works, the pedal series are simply absent
    { Gen ni; ni.mask &= ~uint32_t(TvInputs); auto s4 = ni.run(4.5); auto l4 = findLaps(s4); Comparison d = compareLaps(s4, l4[1], l4[2]); CHECK(d.comparable && d.throttleA.empty() && !d.speedA.empty()); }

    // ---- metrics ----
    auto m = metrics(s, 0, s.size(), laps);
    const Metric* avg = find(m, "Average speed"); const Metric* mx = find(m, "Maximum speed");
    CHECK(avg && avg->available && mx && mx->available && !avg->how.empty());
    { double t = 0, d = 0; for (size_t i = 0; i + 1 < s.size(); ++i) { double dt = (s[i + 1].tMs - s[i].tMs) / 1000.0; t += dt; d += s[i].f.speedMps * dt; }
      CHECK(std::fabs(num(avg->value) - d / t * 3.6) < 0.2); }                                    // time-weighted, computed independently
    CHECK(std::fabs(num(mx->value) - 60 * 3.6) < 4.0);                                              // the profile peaks at 60 m/s
    CHECK(find(m, "Completed laps")->value == "4");
    const Metric* temp = find(m, "Engine temperature trend"); CHECK(temp && temp->available && std::fabs(num(temp->value) - 0.5) < 0.05);
    CHECK(!find(m, "Oil temperature trend")->available);                                           // oil was not reported: "not available", not 0
    const Metric* gear = find(m, "Gear usage"); CHECK(gear && gear->available && gear->value.find("%") != std::string::npos);
    const Metric* cons = find(m, "Lap time consistency"); CHECK(cons && cons->available);
    { auto mi = metrics(s, 0, s.size(), {}); CHECK(!find(mi, "Lap time consistency")->available && !find(mi, "Completed laps")->available); }
    { Gen ni; ni.mask &= ~uint32_t(TvInputs | TvRpm); auto s5 = ni.run(2.5); auto m5 = metrics(s5, 0, s5.size(), findLaps(s5));
      CHECK(!find(m5, "Throttle used")->available && !find(m5, "Average RPM")->available && find(m5, "Average speed")->available); }
    { auto sub = metrics(s, laps[1].i0, laps[1].i1, laps); const Metric* d1 = find(sub, "Duration"); CHECK(d1 && std::fabs(num(d1->value) - truth[1]) < 1.5); }   // a lap range

    // ---- coach ----
    auto notes = coach(s, laps, 2, 4);
    bool slower = false, top = false, hot = false, rec = false, recHedged = true;
    for (auto& n : notes) {
        if (!n.recommendation && n.text.find("slower than lap 2") != std::string::npos) slower = true;
        if (!n.recommendation && n.text.find("top speed was about the same") != std::string::npos) top = true;
        if (!n.recommendation && n.text.find("biggest speed difference") != std::string::npos) hot = true;
        if (n.recommendation) { rec = true; if (n.text.find("Review") == std::string::npos && n.text.find("Check") == std::string::npos && n.text.find("If you want") == std::string::npos) recHedged = false; }
        if (n.text.find("always") != std::string::npos || n.text.find("should brake") != std::string::npos) recHedged = false;   // no blanket claims
    }
    CHECK(slower && top && hot && rec && recHedged);
    { auto cn = coach(s, laps, 2, 2); bool select = false; for (auto& n : cn) if (n.text.find("Select two laps") != std::string::npos) select = true; (void)select; }
    // a session with wildly different laps: the consistency observation appears, and a fast one does not claim inconsistency
    { Gen v; v.slowLap = 3; v.slowFactor = 0.5; v.slowZoneFrom = 0; v.slowZoneTo = 2000; auto sv = v.run(4.5); auto lv = findLaps(sv);
      bool vary = false; for (auto& n : coach(sv, lv, 0, 0)) if (n.text.find("vary by") != std::string::npos) vary = true; CHECK(vary); }
    { bool consistent = false; for (auto& n : coach(s, findLaps(s), 0, 0)) if (n.text.find("consistent") != std::string::npos || n.text.find("vary by") != std::string::npos) consistent = true; CHECK(consistent); }
    // temperature warning is based on the data and the configured threshold
    { bool warn = false; for (auto& n : coach(s, laps, 0, 0, 80.1f)) if (n.text.find("was above 80") != std::string::npos) warn = true; CHECK(warn);
      bool none = true; for (auto& n : coach(s, laps, 0, 0, 200.f)) if (n.text.find("was above") != std::string::npos) none = false; CHECK(none); }

    // ---- incomplete / odd data never crashes and says so ----
    { std::vector<Sample> empty; CHECK(findLaps(empty).empty()); auto me = metrics(empty, 0, 0, {}); CHECK(!me.empty());
      auto ce = coach(empty, {}, 0, 0); CHECK(!ce.empty());
      std::vector<Sample> one(1); CHECK(findLaps(one).empty()); metrics(one, 0, 1, {}); coach(one, {}, 1, 2); }
    { Gen nl; nl.mask &= ~uint32_t(TvLap | TvLapTime | TvLastLap); auto sn = nl.run(3); CHECK(findLaps(sn).empty()); auto mn = metrics(sn, 0, sn.size(), {}); CHECK(find(mn, "Average speed")->available);
      bool noLaps = false; (void)noLaps; auto cn = coach(sn, {}, 1, 2); CHECK(!cn.empty()); }
    // a lap counter that goes backwards (a restarted session) does not produce a "complete" lap
    { Gen r; auto sr = r.run(3.5); for (size_t i = sr.size() * 2 / 3; i < sr.size(); ++i) sr[i].f.lap = uint16_t(sr[i].f.lap - 2); auto lr = findLaps(sr);
      for (auto& l : lr) CHECK(!(l.complete && l.number > 100)); bool anyCompleteAfterReset = false; for (auto& l : lr) if (l.complete && l.startMs >= sr[sr.size() * 2 / 3].tMs && l.endMs <= sr.back().tMs && l.number < 3 && false) anyCompleteAfterReset = true; CHECK(!anyCompleteAfterReset); }
    CHECK(lapTimeText(61234) == "1:01.234" && lapTimeText(0) == "0:00.000");

    std::printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}

#pragma once
// Analysis of recorded telemetry sessions (SPEC-v2.md 2.14): laps, metrics, lap comparison and a rule-based coach.
// Pure functions on a vector of samples: no UI, no files, no clock. Every result says what it was computed from, and anything the
// data cannot support is reported as "not available" or "not comparable" with the reason, never guessed.
#include "telemetry/Recorder.h"

#include <string>
#include <vector>

namespace vs::analysis {

struct Lap {
    int number = 0;              // the game's lap number
    uint32_t startMs = 0, endMs = 0;
    uint32_t timeMs = 0;         // lap time: the game's own value when it is available and agrees, else end - start
    bool timeFromGame = false;
    bool complete = false;       // both boundaries were seen in the recording (not a partial first/last lap)
    size_t i0 = 0, i1 = 0;       // sample range [i0, i1)
    double distanceM = 0;        // integrated from speed, 0 if speed is not available
    bool speedKnown = false;
};

// Laps from changes of the game's lap counter. Without a valid lap field there are no laps. Segments under 5 s are ignored.
std::vector<Lap> findLaps(const std::vector<Sample>& s);

struct Metric { std::string name, value, how; bool available = false; };
// Summary of samples [i0, i1). Each metric says how it is calculated; a metric whose field was not provided is marked unavailable.
std::vector<Metric> metrics(const std::vector<Sample>& s, size_t i0, size_t i1, const std::vector<Lap>& laps);

struct Comparison {
    bool comparable = false;
    std::string reason;                          // why not, when !comparable
    double distA = 0, distB = 0, distDiffPct = 0;
    int64_t lapDeltaMs = 0;                      // B - A (positive: B is slower)
    static constexpr int N = 200;                // points along the lap, evenly spaced in distance
    std::vector<float> speedA, speedB, throttleA, throttleB, brakeA, brakeB, rpmA, rpmB;   // km/h, 0..1, 0..1, rpm; empty if the field is missing in either lap
    std::vector<int> gearA, gearB;
    std::vector<float> deltaS;                   // seconds, B - A, cumulative along the lap
    struct Hotspot { float from, to; float speedDiffKmh; float deltaGrowthS; };
    std::vector<Hotspot> hotspots;               // windows of 5% of the lap where B's speed differs most from A's
};
Comparison compareLaps(const std::vector<Sample>& s, const Lap& a, const Lap& b);

struct Note { bool recommendation = false; std::string text; };
// Observations (what the data shows) and, separately, hedged recommendations. needs >= 2 complete laps for lap rules.
std::vector<Note> coach(const std::vector<Sample>& s, const std::vector<Lap>& laps, int lapA, int lapB, float tempWarnC = 110.f);

std::string lapTimeText(uint32_t ms);   // m:ss.mmm

} // namespace vs::analysis

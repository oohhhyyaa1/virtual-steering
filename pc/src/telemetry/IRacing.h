#pragma once
// iRacing telemetry reader (SPEC-v2.md 2.17). iRacing publishes its telemetry in the memory-mapped file "Local\IRSDKMemMapFileName": a small header,
// a table of variable descriptions (name, type, unit, offset) and up to 4 rotating data buffers. This class turns one snapshot of that memory into a
// TelemetryFrame. It has no Windows calls, so it is tested on every platform with synthetic memory images.
//
// Layout used (checked against the pyirsdk reader): header 0 ver, 4 status (bit 0 = connected), 8 tickRate, 12 sessionInfoUpdate, 16 sessionInfoLen,
// 20 sessionInfoOffset, 24 numVars, 28 varHeaderOffset, 32 numBuf, 36 bufLen; data buffers at 48, 16 bytes each (tickCount, bufOffset, ...);
// variable header 144 bytes (type, offset, count, countAsTime, name[32], desc[64], unit[32]); types 0 char, 1 bool, 2 int, 3 bitfield, 4 float, 5 double.
//
// Every variable is looked up BY NAME and accepted only when its declared type and unit are the expected ones; a variable that is missing, of another
// type or in another unit is "not provided" (its valid bit stays clear), never guessed. All offsets and sizes taken from the memory are range checked.
#include "telemetry/Telemetry.h"
#include "telemetry/Impact.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vs {

class IrsdkReader {
public:
    enum class Result { Ok, NotConnected, Invalid, NoNewData };
    // `mem`/`len`: the whole mapped file. `nowSec`: a monotonic clock in seconds (for collision detection).
    Result read(const uint8_t* mem, size_t len, TelemetryFrame& f, double nowSec);
    const std::string& status() const { return status_; }
    void reset();

private:
    struct Var { bool found = false; int type = 0, offset = 0; };
    enum V { Speed, Rpm, Gear, Throttle, Brake, SteerAngle, SteerMax, Fuel, FuelPct, OilT, WaterT, T0, T1, T2, T3, Lap, LapCur, LapLast, LapBest,
             Pos, EngWarn, Abs, OnTrack, Replay, Surface, LongAcc, LatAcc, kVars };
    bool buildTable(const uint8_t* mem, size_t len, int numVars, int varHeaderOffset);
    double num(V v) const;     // NaN when missing or out of range
    Var var_[kVars];
    std::vector<uint8_t> buf_;
    int tableVars_ = -1, tableOffset_ = -1, lastTick_ = -1;
    std::string status_ = "Waiting for iRacing";
    ImpactDetector impact_;
};

} // namespace vs

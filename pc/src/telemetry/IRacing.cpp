#include "telemetry/IRacing.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace vs {

namespace {
template <class T> bool rd(const uint8_t* m, size_t len, size_t off, T& out) {
    if (off > len || len - off < sizeof(T)) return false;
    std::memcpy(&out, m + off, sizeof(T));
    return true;
}
constexpr size_t kHeaderBufs = 48, kBufStride = 16, kVarSize = 144;
constexpr int kMaxVars = 4096, kMaxBufs = 4;
constexpr size_t kMaxBufLen = 1u << 20;

bool unitIs(const char* u, std::initializer_list<const char*> ok) {
    for (const char* o : ok) {
        size_t n = std::strlen(o);
        if (std::strlen(u) != n) continue;
        bool same = true;
        for (size_t i = 0; i < n; ++i) if (std::tolower(static_cast<unsigned char>(u[i])) != std::tolower(static_cast<unsigned char>(o[i]))) same = false;
        if (same) return true;
    }
    return false;
}
// What each variable must look like to be used: its name, the types accepted (bit per iRacing type) and the units accepted (empty = no check).
struct Want { const char* name; unsigned types; std::initializer_list<const char*> units; };
constexpr unsigned F = (1u << 4) | (1u << 5), I = (1u << 2), B = (1u << 1), BF = (1u << 3), IorBF = I | BF;
} // namespace

void IrsdkReader::reset() { for (auto& v : var_) v = Var{}; tableVars_ = tableOffset_ = lastTick_ = -1; buf_.clear(); status_ = "Waiting for iRacing"; }

bool IrsdkReader::buildTable(const uint8_t* mem, size_t len, int numVars, int varHeaderOffset) {
    static const Want want[kVars] = {
        {"Speed", F, {"m/s"}}, {"RPM", F, {"revs/min"}}, {"Gear", I, {}}, {"Throttle", F, {"%"}}, {"Brake", F, {"%"}},
        {"SteeringWheelAngle", F, {"rad"}}, {"SteeringWheelAngleMax", F, {"rad"}}, {"FuelLevel", F, {"l"}}, {"FuelLevelPct", F, {"%"}},
        {"OilTemp", F, {"C"}}, {"WaterTemp", F, {"C"}}, {"LFtempCM", F, {"C"}}, {"RFtempCM", F, {"C"}}, {"LRtempCM", F, {"C"}}, {"RRtempCM", F, {"C"}},
        {"Lap", I, {}}, {"LapCurrentLapTime", F, {"s"}}, {"LapLastLapTime", F, {"s"}}, {"LapBestLapTime", F, {"s"}},
        {"PlayerCarPosition", I, {}}, {"EngineWarnings", IorBF, {}}, {"BrakeABSactive", B, {}}, {"IsOnTrack", B, {}}, {"IsReplayPlaying", B, {}},
        {"PlayerTrackSurface", I, {}}, {"LongAccel", F, {"m/s^2"}}, {"LatAccel", F, {"m/s^2"}},
    };
    for (auto& v : var_) v = Var{};
    for (int i = 0; i < numVars; ++i) {
        const size_t h = static_cast<size_t>(varHeaderOffset) + static_cast<size_t>(i) * kVarSize;
        if (h > len || len - h < kVarSize) return false;
        int type, offset, count;
        rd(mem, len, h, type); rd(mem, len, h + 4, offset); rd(mem, len, h + 8, count);
        char name[33], unit[33];
        std::memcpy(name, mem + h + 16, 32); name[32] = 0;
        std::memcpy(unit, mem + h + 112, 32); unit[32] = 0;
        if (count != 1 || offset < 0 || type < 0 || type > 5) continue;   // arrays (e.g. per-car values) are not used
        for (int w = 0; w < kVars; ++w) {
            if (var_[w].found || std::strcmp(name, want[w].name) != 0) continue;
            if (!((want[w].types >> type) & 1u)) continue;                          // wrong type: not provided
            if (want[w].units.size() && !unitIs(unit, want[w].units)) continue;     // wrong unit: not provided
            var_[w] = {true, type, offset};
        }
    }
    return true;
}

double IrsdkReader::num(V v) const {
    const Var& d = var_[v];
    if (!d.found) return std::nan("");
    const size_t sz = d.type == 5 ? 8 : d.type == 1 ? 1 : 4;
    if (static_cast<size_t>(d.offset) > buf_.size() || buf_.size() - static_cast<size_t>(d.offset) < sz) return std::nan("");
    const uint8_t* p = buf_.data() + d.offset;
    switch (d.type) {
        case 1: return *p ? 1.0 : 0.0;
        case 2: { int32_t x; std::memcpy(&x, p, 4); return x; }
        case 3: { uint32_t x; std::memcpy(&x, p, 4); return x; }
        case 4: { float x; std::memcpy(&x, p, 4); return std::isfinite(x) ? x : std::nan(""); }
        case 5: { double x; std::memcpy(&x, p, 8); return std::isfinite(x) ? x : std::nan(""); }
        default: return std::nan("");
    }
}

IrsdkReader::Result IrsdkReader::read(const uint8_t* mem, size_t len, TelemetryFrame& f, double nowSec) {
    int status, numVars, varOff, numBuf, bufLen;
    if (!mem || !rd(mem, len, 4, status) || !rd(mem, len, 24, numVars) || !rd(mem, len, 28, varOff) || !rd(mem, len, 32, numBuf) || !rd(mem, len, 36, bufLen)) {
        status_ = "iRacing memory is not readable"; return Result::Invalid;
    }
    if (!(status & 1)) { status_ = "iRacing is running, not connected to a session"; lastTick_ = -1; return Result::NotConnected; }
    if (numVars < 1 || numVars > kMaxVars || varOff < static_cast<int>(kHeaderBufs) || numBuf < 1 || numBuf > kMaxBufs || bufLen < 1 ||
        static_cast<size_t>(bufLen) > kMaxBufLen || static_cast<size_t>(bufLen) > len) {
        status_ = "iRacing memory has an unexpected layout"; return Result::Invalid;
    }
    if (numVars != tableVars_ || varOff != tableOffset_) {
        if (!buildTable(mem, len, numVars, varOff)) { status_ = "iRacing variable table is damaged"; reset(); return Result::Invalid; }
        tableVars_ = numVars; tableOffset_ = varOff; lastTick_ = -1;
    }
    // The newest buffer: highest tick count, with a valid range.
    int bestTick = -1; size_t bestOff = 0, bestEntry = 0;
    for (int i = 0; i < numBuf; ++i) {
        const size_t e = kHeaderBufs + static_cast<size_t>(i) * kBufStride;
        int tick, off;
        if (!rd(mem, len, e, tick) || !rd(mem, len, e + 4, off)) return Result::Invalid;
        if (off < 0 || static_cast<size_t>(off) > len || len - static_cast<size_t>(off) < static_cast<size_t>(bufLen)) continue;
        if (tick > bestTick) { bestTick = tick; bestOff = static_cast<size_t>(off); bestEntry = e; }
    }
    if (bestTick < 0) { status_ = "iRacing has no readable data buffer"; return Result::Invalid; }
    if (bestTick == lastTick_) return Result::NoNewData;
    buf_.assign(mem + bestOff, mem + bestOff + bufLen);
    int again;   // torn-read check: the game rewrote this buffer while we copied it
    if (!rd(mem, len, bestEntry, again) || again != bestTick) return Result::NoNewData;
    lastTick_ = bestTick;

    uint32_t valid = 0;
    auto ok = [&](double v) { return !std::isnan(v); };
    const double speed = num(Speed), rpm = num(Rpm), gear = num(Gear), thr = num(Throttle), brk = num(Brake), sa = num(SteerAngle), sm = num(SteerMax);
    f.sessionState = ok(num(Replay)) && num(Replay) > 0.5 ? SsReplay : (ok(num(OnTrack)) && num(OnTrack) > 0.5 ? SsDriving : SsMenu);
    if (ok(speed)) { f.speedMps = static_cast<float>(std::max(0.0, speed)); valid |= TvSpeed; }
    if (ok(rpm)) { f.rpm = static_cast<float>(std::max(0.0, rpm)); valid |= TvRpm; }
    if (ok(gear) && gear >= -1 && gear <= 12) { f.gear = static_cast<int8_t>(gear); valid |= TvGear; }
    if (ok(thr) && ok(brk) && ok(sa) && ok(sm) && sm > 0.1) {   // one validity bit covers all three, so all three must be real
        f.throttle = static_cast<float>(std::clamp(thr, 0.0, 1.0)); f.brake = static_cast<float>(std::clamp(brk, 0.0, 1.0));
        f.steer = static_cast<float>(std::clamp(sa / sm, -1.0, 1.0)); valid |= TvInputs;
    }
    const double fuel = num(Fuel), pct = num(FuelPct);
    if (ok(fuel) && fuel >= 0) { f.fuelL = static_cast<float>(fuel); valid |= TvFuel; if (ok(pct) && pct > 0.02 && pct <= 1.0) { f.fuelCapL = static_cast<float>(fuel / pct); valid |= TvFuelCap; } }
    if (ok(num(WaterT))) { f.engineTempC = static_cast<float>(num(WaterT)); valid |= TvEngineTemp; }
    if (ok(num(OilT))) { f.oilTempC = static_cast<float>(num(OilT)); valid |= TvOilTemp; }
    if (ok(num(T0)) && ok(num(T1)) && ok(num(T2)) && ok(num(T3))) { for (int i = 0; i < 4; ++i) f.tyreTempC[i] = static_cast<float>(num(static_cast<V>(T0 + i))); valid |= TvTyreTemp; }
    const double lap = num(Lap);
    if (ok(lap) && lap >= 0 && lap < 65535) { f.lap = static_cast<uint16_t>(lap); valid |= TvLap; }
    auto ms = [&](V v, uint32_t& dst, uint32_t bit, bool positiveOnly) {
        const double s = num(v);
        if (ok(s) && (positiveOnly ? s > 0 : s >= 0) && s < 86400.0) { dst = static_cast<uint32_t>(s * 1000.0 + 0.5); valid |= bit; }   // iRacing uses -1 for "none yet"
    };
    ms(LapCur, f.lapMs, TvLapTime, false); ms(LapLast, f.lastLapMs, TvLastLap, true); ms(LapBest, f.bestLapMs, TvBestLap, true);
    const double pos = num(Pos);
    if (ok(pos) && pos > 0 && pos < 256) { f.position = static_cast<uint8_t>(pos); valid |= TvPosition; }
    const double ew = num(EngWarn), abs = num(Abs), surf = num(Surface);
    if (ok(ew) || ok(abs) || ok(surf)) {
        uint8_t fl = 0;
        if (ok(ew) && (static_cast<uint32_t>(ew) & 0x10u)) fl |= TfPitLimiter;      // irsdk_pitSpeedLimiter
        if (ok(abs) && abs > 0.5) fl |= TfAbs;
        if (ok(surf) && surf == 0) fl |= TfOffTrack;                                  // irsdk_OffTrack = 0
        f.flags = fl; valid |= TvFlags;                                               // (iRacing exposes no traction-control activity: TfTc is never set)
    }
    const double lat = num(LatAcc), lon = num(LongAcc);
    if (ok(lat) && ok(lon)) { f.impactG = impact_.update(nowSec, static_cast<float>(lat / 9.80665), static_cast<float>(lon / 9.80665)); valid |= TvImpact; }
    f.valid = valid;
    status_ = "Receiving iRacing telemetry";
    return Result::Ok;
}

} // namespace vs

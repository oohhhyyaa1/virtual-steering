// Tests for the iRacing telemetry reader on synthetic memory images built exactly like iRacing's layout (header, buffer table, 144-byte variable
// headers, rotating data buffers). No game is involved: this proves the parsing, the unit / type checks and the bounds checks, not the game's data.
#include "telemetry/IRacing.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace vs;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

struct VarDef { std::string name; int type; std::string unit; double value; int count = 1; };

struct Image {
    std::vector<uint8_t> m;
    int numBuf = 3, bufLen = 0, varOff = 112, dataStart = 0;
    std::vector<int> offsets;   // offset of each variable inside a buffer
    template <class T> void put(size_t off, T v) { std::memcpy(m.data() + off, &v, sizeof v); }
    Image(const std::vector<VarDef>& vars, bool connected = true, int tick0 = 10, int tick1 = 11, int tick2 = 9) {
        int off = 0;
        for (auto& v : vars) { offsets.push_back(off); off += v.type == 5 ? 8 : v.type == 1 ? 4 : 4; }
        bufLen = (off + 15) / 16 * 16 + 16;
        dataStart = varOff + static_cast<int>(vars.size()) * 144;
        m.assign(static_cast<size_t>(dataStart) + static_cast<size_t>(numBuf) * bufLen, 0);
        put<int>(0, 2); put<int>(4, connected ? 1 : 0); put<int>(8, 60); put<int>(24, static_cast<int>(vars.size())); put<int>(28, varOff);
        put<int>(32, numBuf); put<int>(36, bufLen);
        int ticks[3] = {tick0, tick1, tick2};
        for (int i = 0; i < numBuf; ++i) { put<int>(48 + i * 16, ticks[i]); put<int>(52 + i * 16, dataStart + i * bufLen); }
        for (size_t i = 0; i < vars.size(); ++i) {
            size_t h = static_cast<size_t>(varOff) + i * 144;
            put<int>(h, vars[i].type); put<int>(h + 4, offsets[i]); put<int>(h + 8, vars[i].count);
            std::strncpy(reinterpret_cast<char*>(m.data() + h + 16), vars[i].name.c_str(), 31);
            std::strncpy(reinterpret_cast<char*>(m.data() + h + 112), vars[i].unit.c_str(), 31);
            for (int b = 0; b < numBuf; ++b) set(b, i, vars[i], vars[i].value);
        }
    }
    void set(int buf, size_t i, const VarDef& v, double value) {
        size_t o = static_cast<size_t>(dataStart) + static_cast<size_t>(buf) * bufLen + static_cast<size_t>(offsets[i]);
        switch (v.type) { case 1: m[o] = value ? 1 : 0; break; case 2: put<int32_t>(o, static_cast<int32_t>(value)); break; case 3: put<uint32_t>(o, static_cast<uint32_t>(value)); break;
                          case 4: put<float>(o, static_cast<float>(value)); break; case 5: put<double>(o, value); break; }
    }
};

static std::vector<VarDef> typical() {
    return {
        {"Speed", 4, "m/s", 50.0}, {"RPM", 4, "revs/min", 6500.0}, {"Gear", 2, "", 4}, {"Throttle", 4, "%", 0.75}, {"Brake", 4, "%", 0.1},
        {"SteeringWheelAngle", 4, "rad", -1.0}, {"SteeringWheelAngleMax", 4, "rad", 4.0}, {"FuelLevel", 4, "l", 30.0}, {"FuelLevelPct", 4, "%", 0.5},
        {"OilTemp", 4, "C", 95.0}, {"WaterTemp", 4, "C", 88.0}, {"LFtempCM", 4, "C", 80.0}, {"RFtempCM", 4, "C", 82.0}, {"LRtempCM", 4, "C", 78.0}, {"RRtempCM", 4, "C", 79.0},
        {"Lap", 2, "", 3}, {"LapCurrentLapTime", 4, "s", 41.25}, {"LapLastLapTime", 4, "s", 92.5}, {"LapBestLapTime", 4, "s", 91.0},
        {"PlayerCarPosition", 2, "", 5}, {"EngineWarnings", 3, "irsdk_EngineWarnings", 0x10}, {"BrakeABSactive", 1, "", 1}, {"IsOnTrack", 1, "", 1},
        {"IsReplayPlaying", 1, "", 0}, {"PlayerTrackSurface", 2, "irsdk_TrkLoc", 3}, {"LongAccel", 4, "m/s^2", 0.0}, {"LatAccel", 4, "m/s^2", 0.0},
        {"SomeCarArray", 4, "m/s", 1.0, 64},   // an array variable: ignored
    };
}
static IrsdkReader::Result run(IrsdkReader& r, const Image& im, TelemetryFrame& f, double t = 1.0) { return r.read(im.m.data(), im.m.size(), f, t); }
static bool near(double a, double b, double tol = 1e-3) { return std::fabs(a - b) <= tol; }

int main() {
    // ---- a normal frame ----
    {
        Image im(typical()); IrsdkReader r; TelemetryFrame f;
        CHECK(run(r, im, f) == IrsdkReader::Result::Ok);
        CHECK(near(f.speedMps, 50) && near(f.rpm, 6500) && f.gear == 4 && f.sessionState == SsDriving);
        CHECK(near(f.throttle, 0.75) && near(f.brake, 0.1) && near(f.steer, -0.25));                // -1 rad of 4 rad full lock
        CHECK(near(f.fuelL, 30) && near(f.fuelCapL, 60));                                           // capacity derived from level / percent
        CHECK(near(f.oilTempC, 95) && near(f.engineTempC, 88) && near(f.tyreTempC[1], 82));
        CHECK(f.lap == 3 && f.lapMs == 41250 && f.lastLapMs == 92500 && f.bestLapMs == 91000 && f.position == 5);
        CHECK((f.flags & TfPitLimiter) && (f.flags & TfAbs) && !(f.flags & TfOffTrack) && !(f.flags & TfTc));
        const uint32_t expect = TvSpeed | TvRpm | TvGear | TvInputs | TvFuel | TvFuelCap | TvEngineTemp | TvOilTemp | TvTyreTemp | TvLap | TvLapTime | TvLastLap | TvBestLap | TvPosition | TvFlags | TvImpact;
        CHECK(f.valid == expect);
        CHECK((f.valid & TvMaxRpm) == 0);   // iRacing does not put the rev limit in the telemetry: not claimed
    }
    // ---- no new data until the game writes again; the newest buffer wins ----
    {
        Image im(typical(), true, 10, 12, 11); IrsdkReader r; TelemetryFrame f;
        CHECK(run(r, im, f) == IrsdkReader::Result::Ok);
        CHECK(run(r, im, f) == IrsdkReader::Result::NoNewData);
        auto v = typical(); im.set(1, 0, v[0], 77.0);   // buffer 1 has the highest tick (12): it is the newest
        im.put<int>(48 + 16, 13);                        // the game wrote it again
        TelemetryFrame g; CHECK(run(r, im, g) == IrsdkReader::Result::Ok && near(g.speedMps, 77));
        im.put<int>(48 + 16, 11); im.put<int>(48, 14); im.set(0, 0, v[0], 5.0);   // now buffer 0 is the newest
        TelemetryFrame h; CHECK(run(r, im, h) == IrsdkReader::Result::Ok && near(h.speedMps, 5));
    }
    // ---- states ----
    {
        auto v = typical(); v[22].value = 0; Image menu(v); IrsdkReader r; TelemetryFrame f; run(r, menu, f); CHECK(f.sessionState == SsMenu);   // not in the car
        auto w = typical(); w[23].value = 1; Image rep(w); IrsdkReader r2; TelemetryFrame g; run(r2, rep, g); CHECK(g.sessionState == SsReplay);
        Image off(typical(), false); IrsdkReader r3; TelemetryFrame h; CHECK(run(r3, off, h) == IrsdkReader::Result::NotConnected && r3.status().find("not connected") != std::string::npos);
        auto x = typical(); x[24].value = 0; Image out(x); IrsdkReader r4; TelemetryFrame k; run(r4, out, k); CHECK(k.flags & TfOffTrack);   // PlayerTrackSurface 0 = off track
    }
    // ---- "not provided" is never reported as a value ----
    {
        auto v = typical(); v[0].unit = "km/h"; v[8].name = "Nope"; v[10].type = 2;   // Speed in another unit; no fuel percent; WaterTemp of the wrong type
        Image im(v); IrsdkReader r; TelemetryFrame f; CHECK(run(r, im, f) == IrsdkReader::Result::Ok);
        CHECK(!(f.valid & TvSpeed)); CHECK(f.valid & TvFuel); CHECK(!(f.valid & TvFuelCap)); CHECK(!(f.valid & TvEngineTemp)); CHECK(f.valid & TvRpm);
    }
    {   // inputs need all three of throttle / brake / steering (with its maximum): one validity bit covers them
        auto v = typical(); v[6].name = "Other"; Image im(v); IrsdkReader r; TelemetryFrame f; run(r, im, f); CHECK(!(f.valid & TvInputs));
        auto w = typical(); w[6].value = 0; Image im2(w); IrsdkReader r2; TelemetryFrame g; run(r2, im2, g); CHECK(!(g.valid & TvInputs));   // a zero full lock cannot scale anything
    }
    {   // iRacing's "no lap time yet" is -1: not a time
        auto v = typical(); v[17].value = -1; v[18].value = -1; v[19].value = 0; Image im(v); IrsdkReader r; TelemetryFrame f; run(r, im, f);
        CHECK(!(f.valid & TvLastLap) && !(f.valid & TvBestLap) && !(f.valid & TvPosition) && (f.valid & TvLapTime) && (f.valid & TvLap));
    }
    {   // tyre temperatures only when all four are there
        auto v = typical(); v[14].name = "Missing"; Image im(v); IrsdkReader r; TelemetryFrame f; run(r, im, f); CHECK(!(f.valid & TvTyreTemp));
    }
    {   // NaN and out-of-range values are dropped
        auto v = typical(); v[0].value = std::nan(""); v[2].value = 99; v[7].value = -5; Image im(v); IrsdkReader r; TelemetryFrame f; run(r, im, f);
        CHECK(!(f.valid & TvSpeed) && !(f.valid & TvGear) && !(f.valid & TvFuel));
    }
    // ---- a hit is detected from the real accelerations; braking and cornering are not hits ----
    {
        auto v = typical(); Image im(v); IrsdkReader r; TelemetryFrame f; double t = 1.0; float worst = 0;
        for (int i = 0; i < 40; ++i, t += 1.0 / 60) {          // 2 g of braking building up over 0.5 s
            im.set(0, 25, v[25], -19.6 * i / 40); im.set(0, 26, v[26], 0); im.put<int>(48, 100 + i); im.put<int>(48 + 16, 1); im.put<int>(48 + 32, 1);
            if (run(r, im, f, t) == IrsdkReader::Result::Ok) worst = std::max(worst, f.impactG);
        }
        CHECK(worst == 0.f);
        im.set(0, 25, v[25], -19.6 * 2.0); im.put<int>(48, 200);   // a 4 g jump inside one frame
        if (run(r, im, f, t) == IrsdkReader::Result::Ok) worst = std::max(worst, f.impactG);
        CHECK(worst > 1.5f);
    }
    // ---- hostile or damaged memory never crashes and is refused ----
    {
        Image good(typical()); IrsdkReader r; TelemetryFrame f;
        CHECK(r.read(nullptr, 0, f, 1) == IrsdkReader::Result::Invalid);
        CHECK(r.read(good.m.data(), 10, f, 1) == IrsdkReader::Result::Invalid);                      // truncated header
        auto bad = [&](size_t off, int value) { Image im(typical()); im.put<int>(off, value); IrsdkReader rr; TelemetryFrame ff; return rr.read(im.m.data(), im.m.size(), ff, 1); };
        CHECK(bad(24, 0) == IrsdkReader::Result::Invalid);            // no variables
        CHECK(bad(24, 1 << 30) == IrsdkReader::Result::Invalid);      // absurd variable count
        CHECK(bad(24, -3) == IrsdkReader::Result::Invalid);
        CHECK(bad(28, 1 << 29) == IrsdkReader::Result::Invalid);      // variable table outside the memory
        CHECK(bad(28, 4) == IrsdkReader::Result::Invalid);            // inside the header
        CHECK(bad(32, 0) == IrsdkReader::Result::Invalid && bad(32, 99) == IrsdkReader::Result::Invalid);
        CHECK(bad(36, 0) == IrsdkReader::Result::Invalid && bad(36, -1) == IrsdkReader::Result::Invalid);
        CHECK(bad(36, 1 << 28) == IrsdkReader::Result::Invalid);      // buffer longer than the memory
        CHECK(bad(52, -1) == IrsdkReader::Result::Ok);                // one buffer with a bad offset is skipped; the others are still used
        { Image im(typical()); for (int i = 0; i < 3; ++i) im.put<int>(52 + i * 16, 1 << 28); IrsdkReader rr; TelemetryFrame ff; CHECK(rr.read(im.m.data(), im.m.size(), ff, 1) == IrsdkReader::Result::Invalid); }
        {   // a variable whose offset points outside the buffer is simply not provided
            auto v = typical(); Image im(v); im.put<int>(112 + 4, 1 << 20); IrsdkReader rr; TelemetryFrame ff; CHECK(rr.read(im.m.data(), im.m.size(), ff, 1) == IrsdkReader::Result::Ok && !(ff.valid & TvSpeed) && (ff.valid & TvRpm)); }
        {   // random garbage after a valid header must never crash
            unsigned s = 12345; for (int round = 0; round < 300; ++round) { Image im(typical()); for (int k = 0; k < 40; ++k) { s = s * 1664525u + 1013904223u; im.m[(s >> 8) % im.m.size()] = static_cast<uint8_t>(s >> 24); }
                IrsdkReader rr; TelemetryFrame ff; rr.read(im.m.data(), im.m.size(), ff, 1); } CHECK(true); }
    }
    std::printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}

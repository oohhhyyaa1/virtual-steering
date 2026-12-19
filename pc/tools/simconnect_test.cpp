// Tests for the MSFS flight adapter logic with a fake SimConnect (no simulator, no DLL): the data definition, unit checks and
// conversions, sign handling, reconnecting, quitting, hostile data. Built on Windows and Linux. Run: simconnect_test
#include <cmath>
#include <limits>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <deque>
#include <memory>
#include <vector>

#include "telemetry/SimConnectFlight.h"

using namespace vs;
static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)
static bool near(double a, double b, double tol = 1e-3) { return std::fabs(a - b) <= tol; }

struct Fake : SimConnectApi {
    std::string connectError = "the simulator is not running";
    bool failDefine = false, failRequest = false;
    int connects = 0, defines = 0, closes = 0, requests = 0;
    std::vector<std::string> names, units;
    std::deque<std::vector<uint8_t>> queue; std::deque<Msg> kinds;
    std::vector<uint8_t> cur;
    std::string connect() override { ++connects; return connectError; }
    bool define(int i, const char* n, const char* u) override { ++defines; (void)i; names.push_back(n); units.push_back(u); return !failDefine; }
    bool requestUserAircraft() override { ++requests; return !failRequest; }
    Msg next(const uint8_t*& d, size_t& n) override {
        if (queue.empty()) return Msg::None;
        cur = queue.front(); queue.pop_front(); Msg m = kinds.front(); kinds.pop_front();
        d = cur.data(); n = cur.size(); return m;
    }
    void close() override { ++closes; }
    void push(const double* v, size_t count, Msg m = Msg::Data) {
        std::vector<uint8_t> b(count * 8); if (count) std::memcpy(b.data(), v, b.size()); queue.push_back(b); kinds.push_back(m);
    }
};

static std::vector<double> cruise() {
    std::vector<double> v(FvCount, 0.0);
    v[FvAirspeed] = 120; v[FvAltitude] = 5000; v[FvVsi] = 500; v[FvHeading] = 90; v[FvPitch] = -3; v[FvBank] = 10;
    v[FvGForce] = 1.1; v[FvFlaps] = 0.25; v[FvGear] = 0; v[FvRpm] = 2400; v[FvFuel] = 40;
    return v;
}

int main() {
    // ---- the data definition is exactly what the docs name, in a fixed order ----
    CHECK(std::strcmp(kFlightVars[FvAirspeed].name, "AIRSPEED INDICATED") == 0 && std::strcmp(kFlightVars[FvAirspeed].units, "knots") == 0);
    CHECK(std::strcmp(kFlightVars[FvAltitude].name, "INDICATED ALTITUDE") == 0 && std::strcmp(kFlightVars[FvAltitude].units, "feet") == 0);
    CHECK(std::strcmp(kFlightVars[FvPitch].name, "PLANE PITCH DEGREES") == 0 && std::strcmp(kFlightVars[FvPitch].units, "degrees") == 0);
    CHECK(std::strcmp(kFlightVars[FvRpm].name, "GENERAL ENG RPM:1") == 0);

    // ---- decode: conversions and signs ----
    {
        auto v = cruise(); TelemetryFrame f;
        CHECK(decodeFlight(v.data(), v.size(), f));
        CHECK((f.valid & TvFlightMask) == TvFlightMask && (f.valid & (TvRpm | TvFuel)) == (TvRpm | TvFuel));
        CHECK(near(f.airspeedMps, 120 * 0.514444, 1e-3) && near(f.altitudeM, 5000 * 0.3048, 1e-2) && near(f.vsiMps, 500 * 0.00508, 1e-4));
        CHECK(near(f.headingDeg, 90) && near(f.gForce, 1.1) && near(f.flaps, 0.25) && f.gearDown == 0);
        CHECK(near(f.pitchDeg, -kPitchSign * 3) && near(f.bankDeg, kBankSign * 10));     // the documented-unknown sign lives in one constant
        CHECK(near(f.fuelL, 40 * 3.785411784, 1e-2) && near(f.rpm, 2400));
    }
    // heading wraps into 0..360
    { auto v = cruise(); TelemetryFrame f; v[FvHeading] = -10; decodeFlight(v.data(), v.size(), f); CHECK(near(f.headingDeg, 350)); }
    { auto v = cruise(); TelemetryFrame f; v[FvHeading] = 725; decodeFlight(v.data(), v.size(), f); CHECK(near(f.headingDeg, 5)); }
    // gear handle, flaps clamp
    { auto v = cruise(); TelemetryFrame f; v[FvGear] = 1.0; v[FvFlaps] = 1.005; decodeFlight(v.data(), v.size(), f); CHECK(f.gearDown == 1 && f.flaps == 1.0f); }

    // ---- implausible or non-finite values stay invalid, never zero ----
    {
        auto v = cruise(); TelemetryFrame f;
        v[FvAirspeed] = std::nan(""); v[FvAltitude] = 1e9; v[FvVsi] = -1e9; v[FvGForce] = 500; v[FvPitch] = 200; v[FvBank] = std::numeric_limits<double>::infinity();
        CHECK(decodeFlight(v.data(), v.size(), f));                       // heading, flaps, gear, rpm, fuel are still fine
        CHECK(!(f.valid & TvAirspeed) && !(f.valid & TvAltitude) && !(f.valid & TvVsi) && !(f.valid & TvGForce) && !(f.valid & TvPitch) && !(f.valid & TvBank));
        CHECK((f.valid & TvHeading) && (f.valid & TvFlaps) && (f.valid & TvGearDown));
    }
    { std::vector<double> v(FvCount, std::nan("")); TelemetryFrame f; CHECK(!decodeFlight(v.data(), v.size(), f)); CHECK(f.valid == 0); }
    { double v[3] = {1, 2, 3}; TelemetryFrame f; CHECK(!decodeFlight(v, 3, f) && !decodeFlight(nullptr, 0, f)); }

    // ---- adapter: waits for the sim, retries gently, defines everything once ----
    {
        double t = 100; auto fake = std::make_unique<Fake>(); Fake* F = fake.get();
        SimConnectAdapter a(std::move(fake), [&] { return t; });
        TelemetryFrame out;
        CHECK(!a.poll(out) && F->connects == 1 && a.status().find("Waiting for Microsoft Flight Simulator") == 0);
        t += 0.5; CHECK(!a.poll(out) && F->connects == 1);                // not retried yet
        t += 2.0; CHECK(!a.poll(out) && F->connects == 2);
        F->connectError.clear(); t += 2.5;
        CHECK(!a.poll(out) && F->connects == 3 && F->defines == FvCount && F->requests == 1);   // connected, no data yet
        CHECK(F->names[FvVsi] == "VERTICAL SPEED" && F->units[FvVsi] == "feet per minute");
        auto v = cruise(); F->push(v.data(), v.size());
        CHECK(a.poll(out) && (out.valid & TvAirspeed) && out.sessionState == SsDriving && a.status() == "Receiving flight data");
        // the latest of several queued frames wins
        v[FvAirspeed] = 130; F->push(v.data(), v.size()); v[FvAirspeed] = 140; F->push(v.data(), v.size());
        CHECK(a.poll(out) && near(out.airspeedMps, 140 * 0.514444, 1e-3));
        // other messages and short blocks are ignored without losing the connection
        F->push(nullptr, 0, SimConnectApi::Msg::Other); F->push(v.data(), 3);
        CHECK(!a.poll(out) && F->closes == 0);
        // no data for a while: still connected, status explains
        t += 6; CHECK(!a.poll(out) && a.status().find("no flight data") != std::string::npos);
        // the simulator quits: closed once, then it waits and reconnects later
        F->push(nullptr, 0, SimConnectApi::Msg::Quit);
        CHECK(!a.poll(out) && F->closes == 1 && a.status().find("closed") != std::string::npos);
        int before = F->connects; t += 0.5; a.poll(out); CHECK(F->connects == before);
        t += 3; a.poll(out); CHECK(F->connects == before + 1 && F->defines == 2 * FvCount);
    }
    // a definition or request the sim refuses drops the connection and retries later (no half-working state)
    {
        double t = 0; auto fake = std::make_unique<Fake>(); Fake* F = fake.get(); F->connectError.clear(); F->failDefine = true;
        SimConnectAdapter a(std::move(fake), [&] { return t; }); TelemetryFrame out;
        CHECK(!a.poll(out) && F->closes == 1 && a.status().find("definition") != std::string::npos);
        F->failDefine = false; F->failRequest = true; t += 3; CHECK(!a.poll(out) && F->closes == 2 && a.status().find("request") != std::string::npos);
    }
    // a flood is bounded: no more than 64 messages per poll
    {
        double t = 0; auto fake = std::make_unique<Fake>(); Fake* F = fake.get(); F->connectError.clear();
        SimConnectAdapter a(std::move(fake), [&] { return t; }); TelemetryFrame out; a.poll(out);
        auto v = cruise(); for (int i = 0; i < 500; ++i) F->push(v.data(), v.size());
        CHECK(a.poll(out)); CHECK(F->queue.size() == 500 - 64);
    }

    // ---- where SimConnect.dll is: saved, validated, never trusted blindly ----
    {
        auto f = std::filesystem::temp_directory_path() / "vs_simconnect_path_test.txt"; std::filesystem::remove(f);
        vs::loadSimConnectPath(f); CHECK(vs::simConnectPath().empty());
        std::string err;
#ifdef _WIN32
        const std::string good = "C:\\MSFS SDK\\SimConnect SDK\\lib\\SimConnect.dll";
#else
        const std::string good = "/opt/msfs/SimConnect SDK/lib/SimConnect.dll";
#endif
        CHECK(vs::setSimConnectPath(good, err) && vs::simConnectPath() == good && err.empty());
        CHECK(vs::setSimConnectPath("\"" + good + "\"  ", err) && vs::simConnectPath() == good);      // pasted with quotes (Explorer's "Copy as path") and spaces
        vs::loadSimConnectPath(f); CHECK(vs::simConnectPath() == good);                              // survives a restart
        CHECK(!vs::setSimConnectPath("SimConnect.dll", err) && !err.empty() && vs::simConnectPath() == good);   // relative: refused, the old value stays
        CHECK(!vs::setSimConnectPath(good + ".exe", err) && !vs::setSimConnectPath("/tmp/evil.dll", err) && !vs::setSimConnectPath(std::string(600, 'a'), err));
        CHECK(vs::setSimConnectPath("", err) && vs::simConnectPath().empty());                       // empty = back to searching
        { std::ofstream o(f, std::ios::trunc); o << "not-absolute.dll\n"; } vs::loadSimConnectPath(f); CHECK(vs::simConnectPath().empty());   // a damaged file is ignored
        { std::ofstream o(f, std::ios::trunc); o << good << "\r\n"; } vs::loadSimConnectPath(f); CHECK(vs::simConnectPath() == good);       // CRLF is fine
        CHECK(!vs::simConnectDefaultFolders().empty());
        std::filesystem::remove(f);
    }

    if (g_fail) { std::printf("%d FAILED\n", g_fail); return 1; }
    std::printf("ALL PASSED\n");
    return 0;
}

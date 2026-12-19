#include "telemetry/SimConnectFlight.h"

#include <cmath>
#include <cstring>

namespace vs {

const FlightVar kFlightVars[FvCount] = {
    {"AIRSPEED INDICATED", "knots"},
    {"INDICATED ALTITUDE", "feet"},
    {"VERTICAL SPEED", "feet per minute"},
    {"PLANE HEADING DEGREES MAGNETIC", "degrees"},
    {"PLANE PITCH DEGREES", "degrees"},
    {"PLANE BANK DEGREES", "degrees"},
    {"G FORCE", "gforce"},
    {"FLAPS HANDLE PERCENT", "percent over 100"},
    {"GEAR HANDLE POSITION", "percent over 100"},
    {"GENERAL ENG RPM:1", "rpm"},
    {"FUEL TOTAL QUANTITY", "gallons"},
};

namespace {
constexpr double kKnotMps = 0.514444, kFootM = 0.3048, kFpmMps = 0.00508, kGallonL = 3.785411784;
bool inRange(double x, double lo, double hi) { return std::isfinite(x) && x >= lo && x <= hi; }
} // namespace

bool decodeFlight(const double* v, size_t n, TelemetryFrame& f) {
    if (!v || n < FvCount) return false;
    uint32_t m = 0;
    if (inRange(v[FvAirspeed], 0, 1500)) { f.airspeedMps = float(v[FvAirspeed] * kKnotMps); m |= TvAirspeed; }
    if (inRange(v[FvAltitude], -2000, 130000)) { f.altitudeM = float(v[FvAltitude] * kFootM); m |= TvAltitude; }
    if (inRange(v[FvVsi], -60000, 60000)) { f.vsiMps = float(v[FvVsi] * kFpmMps); m |= TvVsi; }
    if (std::isfinite(v[FvHeading]) && std::fabs(v[FvHeading]) < 1e6) {
        double h = std::fmod(v[FvHeading], 360.0); if (h < 0) h += 360.0;
        f.headingDeg = float(h); m |= TvHeading;
    }
    if (inRange(v[FvPitch], -90, 90)) { f.pitchDeg = float(v[FvPitch] * kPitchSign); m |= TvPitch; }
    if (inRange(v[FvBank], -180, 180)) { f.bankDeg = float(v[FvBank] * kBankSign); m |= TvBank; }
    if (inRange(v[FvGForce], -20, 30)) { f.gForce = float(v[FvGForce]); m |= TvGForce; }
    if (inRange(v[FvFlaps], -0.01, 1.01)) { f.flaps = float(std::fmin(1.0, std::fmax(0.0, v[FvFlaps]))); m |= TvFlaps; }
    if (inRange(v[FvGear], -0.01, 1.01)) { f.gearDown = v[FvGear] > 0.5 ? 1 : 0; m |= TvGearDown; }
    if (inRange(v[FvRpm], 0, 20000)) { f.rpm = float(v[FvRpm]); m |= TvRpm; }
    if (inRange(v[FvFuel], 0, 100000)) { f.fuelL = float(v[FvFuel] * kGallonL); m |= TvFuel; }
    f.valid |= m;
    return (m & TvFlightMask) != 0;
}

SimConnectAdapter::SimConnectAdapter(std::unique_ptr<SimConnectApi> api, std::function<double()> nowSec)
    : api_(std::move(api)), now_(std::move(nowSec)) {}

SimConnectAdapter::~SimConnectAdapter() { if (api_ && connected_) api_->close(); }

void SimConnectAdapter::drop(const char* why, double now) {
    api_->close();                                                   // also when the connection never finished: the handle from Open must not leak
    connected_ = false; nextTry_ = now + 2.0; state_ = why;
}

bool SimConnectAdapter::poll(TelemetryFrame& out) {
    const double now = now_();
    if (!connected_) {
        if (now < nextTry_) return false;
        nextTry_ = now + 2.0;                                        // retry gently: Open fails at once when the sim is not running
        std::string err = api_->connect();
        if (!err.empty()) { state_ = "Waiting for Microsoft Flight Simulator (" + err + ")"; return false; }
        for (int i = 0; i < FvCount; ++i) {
            if (!api_->define(i, kFlightVars[i].name, kFlightVars[i].units)) { drop("SimConnect refused the data definition", now); return false; }
        }
        if (!api_->requestUserAircraft()) { drop("SimConnect refused the data request", now); return false; }
        connected_ = true; lastData_ = now; state_ = "Connected to Microsoft Flight Simulator, waiting for a flight";
    }
    bool got = false;
    for (int i = 0; i < 64; ++i) {                                   // drain a bounded number of messages per poll
        const uint8_t* p = nullptr; size_t n = 0;
        SimConnectApi::Msg m = api_->next(p, n);
        if (m == SimConnectApi::Msg::None) break;
        if (m == SimConnectApi::Msg::Quit) { drop("Microsoft Flight Simulator closed", now); return got; }
        if (m != SimConnectApi::Msg::Data || !p || n < FvCount * sizeof(double)) continue;
        double v[FvCount]; std::memcpy(v, p, sizeof v);              // the block need not be 8-byte aligned
        TelemetryFrame f; f.sessionState = SsDriving;
        if (decodeFlight(v, FvCount, f)) { out = f; got = true; lastData_ = now; state_ = "Receiving flight data"; }
    }
    if (!got && now - lastData_ > 5.0 && connected_) state_ = "Connected, no flight data (in the menu or paused?)";
    return got;
}

} // namespace vs

#include "telemetry/SimConnectFlight.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>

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

namespace {
std::mutex g_pathMu; std::string g_path; std::filesystem::path g_file;
std::string lower(std::string x) { for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return x; }
} // namespace

void loadSimConnectPath(const std::filesystem::path& file) {
    std::lock_guard l(g_pathMu); g_file = file; g_path.clear();
    std::ifstream in(file); std::string line;
    if (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
        std::string e; std::filesystem::path p(line);
        if (!line.empty() && line.size() < 500 && p.is_absolute() && lower(p.filename().string()) == "simconnect.dll") g_path = line;   // a damaged or odd file is ignored
    }
}

bool setSimConnectPath(const std::string& path, std::string& err) {
    std::string p = path;
    while (!p.empty() && (p.back() == ' ' || p.back() == '\r' || p.back() == '\n')) p.pop_back();
    while (!p.empty() && p.front() == ' ') p.erase(p.begin());
    if (p.size() >= 2 && p.front() == '"' && p.back() == '"') p = p.substr(1, p.size() - 2);       // a path pasted from Explorer's "Copy as path"
    if (!p.empty()) {
        std::filesystem::path fp(p);
        if (p.size() > 500 || !fp.is_absolute()) { err = "Give the full path, for example C:\\MSFS SDK\\SimConnect SDK\\lib\\SimConnect.dll"; return false; }
        if (lower(fp.filename().string()) != "simconnect.dll") { err = "The file must be called SimConnect.dll"; return false; }
    }
    std::lock_guard l(g_pathMu); g_path = p; err.clear();
    if (!g_file.empty()) { std::ofstream out(g_file, std::ios::trunc); if (out) out << p << "\n"; else { err = "Could not save the setting"; return false; } }
    return true;
}

std::string simConnectPath() { std::lock_guard l(g_pathMu); return g_path; }

std::vector<std::string> simConnectDefaultFolders() {
    return {"next to VirtualSteering.exe", "the folder in the MSFS_SDK environment variable (\\SimConnect SDK\\lib)", "the folder in the MSFS2024_SDK environment variable (\\SimConnect SDK\\lib)",
            "C:\\MSFS SDK\\SimConnect SDK\\lib", "C:\\MSFS 2024 SDK\\SimConnect SDK\\lib"};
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

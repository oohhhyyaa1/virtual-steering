#pragma once
// Flight telemetry from Microsoft Flight Simulator through SimConnect (SPEC-v2.md 2.18).
//
// The SimConnect calls sit behind SimConnectApi so everything else (the data definition, unit checks, conversion, reconnecting
// and message handling) is plain portable C++ that is tested without the game. The Windows implementation of SimConnectApi
// (in Telemetry.cpp) loads SimConnect.dll at run time: the SDK is not shipped with this app.
#include <cstddef>
#include <filesystem>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "telemetry/Telemetry.h"


namespace vs {

struct FlightVar { const char* name; const char* units; };
// The data definition, in this order. Every value is requested as FLOAT64 in exactly these units (SimConnect converts).
enum FlightIndex { FvAirspeed, FvAltitude, FvVsi, FvHeading, FvPitch, FvBank, FvGForce, FvFlaps, FvGear, FvRpm, FvFuel, FvCount };
extern const FlightVar kFlightVars[FvCount];

// SimConnect's PLANE PITCH DEGREES and PLANE BANK DEGREES have a sign the MSFS documentation does not state. Widely reported:
// positive pitch = nose DOWN and positive bank = LEFT wing down, the opposite of what a cockpit shows. These two constants turn
// them into nose-up-positive and right-wing-down-positive. NOT verified against the running simulator: if a dashboard shows
// pitch or bank the wrong way round, these are the only two numbers to change.
constexpr double kPitchSign = -1.0, kBankSign = -1.0;

// Turns one SimConnect data block (FvCount doubles, in the units above) into a frame. A value that is not a number or is
// outside what is physically plausible stays invalid, never zero. Returns true when at least one flight value is valid.
bool decodeFlight(const double* v, size_t n, TelemetryFrame& f);

// Where SimConnect.dll is. Nothing set = look in the usual places (next to the app, the SDK folders named by MSFS_SDK / MSFS2024_SDK, and the
// default SDK install folders). A path typed in Studio is saved in `simconnect_path.txt` and tried first. The DLL itself is Microsoft's and is
// never shipped with this app (the MSFS SDK licence does not say it may be).
void loadSimConnectPath(const std::filesystem::path& file);           // at startup; remembers the file for saving
bool setSimConnectPath(const std::string& path, std::string& err);    // "" clears; otherwise an absolute path ending in SimConnect.dll; saved
std::string simConnectPath();
std::vector<std::string> simConnectDefaultFolders();                  // shown to the user, tried in this order after the configured path

class SimConnectApi {
public:
    enum class Msg { None, Data, Quit, Other };
    virtual ~SimConnectApi() = default;
    // Connect to the simulator. Empty string = connected, otherwise the reason (shown in Studio).
    virtual std::string connect() = 0;
    virtual bool define(int index, const char* name, const char* units) = 0;
    virtual bool requestUserAircraft() = 0;
    // One pending message. For Data, `data` points at `n` bytes holding the doubles; valid until the next call.
    virtual Msg next(const uint8_t*& data, size_t& n) = 0;
    virtual void close() = 0;
};

class SimConnectAdapter : public Adapter {
public:
    // nowSec: a monotonic clock in seconds; injected so tests need no waiting.
    SimConnectAdapter(std::unique_ptr<SimConnectApi> api, std::function<double()> nowSec);
    ~SimConnectAdapter() override;
    bool poll(TelemetryFrame& out) override;
    std::string status() override { return state_; }

private:
    void drop(const char* why, double now);
    std::unique_ptr<SimConnectApi> api_;
    std::function<double()> now_;
    bool connected_ = false;
    double nextTry_ = 0, lastData_ = 0;
    std::string state_ = "Waiting for Microsoft Flight Simulator";
};

} // namespace vs

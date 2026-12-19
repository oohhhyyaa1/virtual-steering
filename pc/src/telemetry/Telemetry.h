#pragma once
// Game telemetry: one adapter per game, normalized into TelemetryFrame. Runs on its own thread; the controller
// output never waits on it. Missing values are flagged invalid, never sent as zero. See SPEC-v2.md §2.3.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace vs {

enum TelemetryValid : uint32_t {
    TvSpeed = 1u << 0, TvRpm = 1u << 1, TvMaxRpm = 1u << 2, TvGear = 1u << 3, TvFuel = 1u << 4, TvFuelCap = 1u << 5,
    TvEngineTemp = 1u << 6, TvOilTemp = 1u << 7, TvTyreTemp = 1u << 8, TvLap = 1u << 9, TvLapTime = 1u << 10,
    TvLastLap = 1u << 11, TvBestLap = 1u << 12, TvPosition = 1u << 13, TvFlags = 1u << 14, TvInputs = 1u << 15,
    TvImpact = 1u << 16, TvSurface = 1u << 17, TvSlip = 1u << 18,
    // Flight data (flight simulators only; SPEC-v2.md 2.18). Bits 19..27 travel in an optional trailer of TELEMETRY.
    TvAirspeed = 1u << 19, TvAltitude = 1u << 20, TvVsi = 1u << 21, TvHeading = 1u << 22, TvPitch = 1u << 23,
    TvBank = 1u << 24, TvGForce = 1u << 25, TvFlaps = 1u << 26, TvGearDown = 1u << 27,
    TvFlightMask = 0x0FF80000u,
};
enum TelemetryFlag : uint8_t { TfAbs = 1, TfTc = 2, TfPitLimiter = 4, TfOffTrack = 8 };
enum SessionState : uint8_t { SsNone = 0, SsMenu = 1, SsDriving = 2, SsPaused = 3, SsReplay = 4 };

struct TelemetryFrame {
    uint32_t valid = 0;
    uint8_t gameId = 0;
    uint8_t sessionState = SsNone;
    float speedMps = 0, rpm = 0, maxRpm = 0;
    int8_t gear = 0;              // -1 R, 0 N, 1..n
    float fuelL = 0, fuelCapL = 0, engineTempC = 0, oilTempC = 0;
    float tyreTempC[4] = {};
    uint16_t lap = 0;
    uint32_t lapMs = 0, lastLapMs = 0, bestLapMs = 0;
    uint8_t position = 0, flags = 0;
    float throttle = 0, brake = 0, steer = 0;
    // Used by force feedback only (not sent to the phone):
    float impactG = 0;            // size of a sudden change in acceleration
    float surfaceRumble = 0;      // 0..1 kerb / rough surface, when the game reports it
    float slip = 0;               // worst tyre's combined slip, 1.0 = at the limit of grip (valid only with TvSlip)
    // Flight (each valid only with its own bit). Metric on the wire; the phone converts for display.
    float airspeedMps = 0, altitudeM = 0, vsiMps = 0;    // indicated airspeed, indicated altitude, vertical speed (+ = climbing)
    float headingDeg = 0, pitchDeg = 0, bankDeg = 0;     // heading 0..360 magnetic; pitch + = nose up; bank + = right wing down
    float gForce = 0, flaps = 0;                         // flaps 0..1 (handle position)
    uint8_t gearDown = 0;                                // landing gear handle down
};

class Adapter {
public:
    virtual ~Adapter() = default;
    // Non-blocking (or short-timeout) read. True when `out` holds fresh data.
    virtual bool poll(TelemetryFrame& out) = 0;
    virtual std::string status() = 0;
};

// For the Studio "Game Integrations" page.
struct AdapterInfo {
    std::string type;          // "ac_shm", "outgauge", "forza", "none"
    std::string state;
    bool receiving = false;
    double rateHz = 0;
    uint32_t validMask = 0;    // fields the game has provided recently
};

class SessionRecorder;

class TelemetryManager {
public:
    void start();
    void stop();
    // Pick the adapter for the active profile. port 0 = the adapter's default.
    void select(uint8_t gameId, const std::string& type, int port, const std::string& gameName = "");
    // Every fresh frame is also handed to the recorder (if set). Call before start().
    void setRecorder(SessionRecorder* r) { recorder_ = r; }
    // Latest frame if it is fresher than maxAgeMs.
    bool latest(TelemetryFrame& out, int maxAgeMs = 1000);
    AdapterInfo info();

private:
    void run();
    using Clock = std::chrono::steady_clock;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::mutex mu_;
    std::string wantType_ = "none", haveType_;
    int wantPort_ = 0, havePort_ = -1;
    uint8_t gameId_ = 0;
    std::string gameName_;
    SessionRecorder* recorder_ = nullptr;
    std::unique_ptr<Adapter> adapter_;
    TelemetryFrame frame_;
    Clock::time_point frameAt_{};
    AdapterInfo info_;
    int count_ = 0;
    Clock::time_point rateStart_ = Clock::now();
    uint32_t seenMask_ = 0;
};

const char* adapterDisplayName(const std::string& type);

} // namespace vs

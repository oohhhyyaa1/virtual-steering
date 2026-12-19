#pragma once
// Telemetry recording and the session library (SPEC-v2.md 2.13).
//
// A recording is a versioned binary file: header (magic, version, record size, JSON metadata), fixed-size records with real
// timestamps and the validity mask of every sample, and an end marker written on a clean stop. A file without the end marker
// (crash, power loss, full disk) is still readable up to its last complete record and is reported as INCOMPLETE. A value the game
// did not provide keeps its validity bit cleared: nothing is stored as an invented zero.
//
// The recorder is a worker with a bounded queue. submit() never touches the disk and never blocks beyond a short lock; if the
// writer cannot keep up, samples are dropped and counted (the count is shown and saved in the file).
#include "telemetry/Telemetry.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vs {

struct Sample { uint32_t tMs = 0; TelemetryFrame f; };   // tMs = milliseconds since the recording started

struct SessionInfo {
    std::filesystem::path path;
    std::string name;            // what the user sees (renamable); defaults to "<game> <date time>"
    std::string game;            // adapter / game name at recording time
    uint8_t gameId = 0;
    std::string startIso;        // local date and time, "2026-12-19 14:03:22"
    uint64_t startUnixMs = 0;
    uint32_t samples = 0;
    uint32_t dropped = 0;        // samples the recorder had to drop (queue full)
    uint32_t durationMs = 0;
    uint32_t validMask = 0;      // fields that were valid in at least one sample
    bool complete = false;       // clean end marker present
    uint64_t bytes = 0;
    std::string error;           // why it could not be read, empty if fine
};

class SessionRecorder {
public:
    static constexpr size_t kQueueCap = 4096;          // frames waiting for the writer (about 2 minutes at 30 Hz)
    static constexpr uint32_t kMaxRecordingMs = 6u * 3600u * 1000u;   // a recording stops by itself after 6 hours
    ~SessionRecorder() { stop(); }

    struct Status {
        bool recording = false; bool autoStarted = false; uint32_t samples = 0, dropped = 0, durationMs = 0;
        std::string file, error, game;
    };

    // Where recordings go (created if needed). Call once at startup.
    void setFolder(const std::filesystem::path& dir);
    std::filesystem::path folder() const { std::lock_guard l(mu_); return dir_; }

    // Manual control. start() returns false with `err` set if the file cannot be created.
    bool start(const std::string& game, uint8_t gameId, std::string& err, bool automatic = false);
    void stop();
    bool active() const { return running_; }
    Status status() const;

    // Automatic recording (off by default). Persisted in <folder>/recording.cfg.
    void setAuto(bool on);
    bool autoEnabled() const { return auto_; }

    // Called by the telemetry thread for every fresh frame: handles auto start/stop, pausing outside driving, and queueing.
    void feed(const TelemetryFrame& f, const std::string& game);

    // Called by the telemetry thread every loop, also when no frames arrive: ends an automatic recording whose game has gone quiet.
    void tick();

    // Test hook: stop the writer from draining so queue overflow can be exercised deterministically.
    void pauseWriterForTest(bool p) { writerPaused_ = p; cv_.notify_all(); }
    void setAutoStopForTest(std::chrono::milliseconds m) { autoStopAfter_ = m; }

private:
    void writerLoop();
    void closeFile(bool clean);
    bool submit(const TelemetryFrame& f, uint32_t tMs);

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Sample> q_;
    std::thread th_;
    std::atomic<bool> running_{false}, stopping_{false}, writerPaused_{false};
    std::filesystem::path dir_, file_;
    std::FILE* fp_ = nullptr;
    std::string game_, error_;
    uint8_t gameId_ = 0;
    std::atomic<bool> auto_{false};
    bool autoStarted_ = false;
    std::chrono::steady_clock::time_point t0_{}, lastDriving_{};
    std::atomic<uint32_t> written_{0}, dropped_{0};
    std::atomic<uint32_t> lastT_{0}, validMask_{0};
    std::chrono::milliseconds autoStopAfter_{10000};   // an automatic recording ends this long after driving stopped
};

namespace sessions {

constexpr uint16_t kVersion = 1;
constexpr uint16_t kRecordSize = 96;               // the base record (every recording has at least this)
constexpr uint16_t kFlightTail = 36;               // optional tail: 8 floats + gear + padding. Old files simply lack it.
constexpr uint16_t kRecordSizeWrite = kRecordSize + kFlightTail;   // what the recorder writes now (the header carries the size)
constexpr uint64_t kMaxLoadBytes = 256ull << 20;   // refuse to load a file larger than this into memory

SessionInfo inspect(const std::filesystem::path& file);      // reads the whole file
SessionInfo quickInfo(const std::filesystem::path& file);    // header + end marker only when the recording ended cleanly
bool load(const std::filesystem::path& file, SessionInfo& info, std::vector<Sample>& out);
std::vector<SessionInfo> list(const std::filesystem::path& dir);               // newest first
bool exportCsv(const std::filesystem::path& file, const std::filesystem::path& csv, std::string& err);
bool rename(const std::filesystem::path& file, const std::string& newName);
bool remove(const std::filesystem::path& file);

// Writers/readers of one record, exposed for tests.
void encode(const Sample& s, uint8_t out[kRecordSize]);
void decode(const uint8_t in[kRecordSize], Sample& s);
// Base record plus the flight tail. decodeFull reads the tail only when the file's record size includes it.
void encodeFull(const Sample& s, uint8_t out[kRecordSizeWrite]);
void decodeFull(const uint8_t* in, uint16_t recordSize, Sample& s);

} // namespace sessions
} // namespace vs

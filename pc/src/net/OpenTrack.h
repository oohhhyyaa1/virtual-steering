#pragma once
// Head tracking output for OpenTrack (SPEC-v2.md 2.20). The phone sends its orientation (HEAD_POSE messages); this forwards it as an
// OpenTrack "UDP over network" datagram to 127.0.0.1: 48 bytes = six little-endian IEEE doubles x, y, z (centimetres) and yaw, pitch,
// roll (degrees), default port 4242, as documented by OpenTrack. The phone measures rotation only, so x, y, z are always 0.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

namespace vs {

// The 48-byte datagram for one pose (pure; tested byte for byte).
void encodeOpenTrack(double yawDeg, double pitchDeg, double rollDeg, uint8_t out[48]);

struct HeadTrackStatus {
    bool enabled = false; int port = 4242;
    uint64_t received = 0, sent = 0;        // poses received from the phone / datagrams sent to OpenTrack
    double lastRxAgeMs = -1;                // since the last pose from the phone, -1 = none yet
    std::string error;                      // empty when fine
};

class OpenTrackOut {
public:
    OpenTrackOut() = default;
    ~OpenTrackOut();
    OpenTrackOut(const OpenTrackOut&) = delete; OpenTrackOut& operator=(const OpenTrackOut&) = delete;

    // Loads / saves "enabled=0|1" and "port=N" (off by default). Call once at startup, before sessions run.
    void load(const std::filesystem::path& file);
    void configure(bool enabled, int port);          // also saves
    // A pose from the phone. Invalid (tracking lost) or disabled: nothing is sent. Values must be finite and within +-360 degrees.
    void onPose(bool valid, float yaw, float pitch, float roll);
    HeadTrackStatus status();

private:
    void save();
    bool ensureSocket();
    std::mutex mu_;
    std::filesystem::path file_;
    bool enabled_ = false; int port_ = 4242;
    uint64_t received_ = 0, sent_ = 0;
    std::chrono::steady_clock::time_point lastRx_{};
    std::string error_;
    int64_t sock_ = -1;                               // SOCKET, kept as an integer to avoid the socket headers here
};

} // namespace vs

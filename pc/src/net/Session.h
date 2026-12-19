#pragma once
// Protocol v2 state: the shared Hub (active profile + what the phone reported) and one Session per live link.
// None of this is touched by the 250 Hz output loop.
#include "InputState.h"
#include "net/ProtocolV2.h"
#include "net/Trust.h"
#include "net/ChunkPacer.h"
#include "feedback/ForceFeedback.h"
#include "telemetry/Telemetry.h"
#include "net/OpenTrack.h"
#include "net/Devices.h"

#include <atomic>
#include <deque>
#include <memory>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace vs {

// Payload of a v2 TELEMETRY message (SPEC-v2.md 2.3, plus the flight trailer in 2.18). A free function so the wire layout is testable.
std::vector<uint8_t> encodeTelemetryPayload(const TelemetryFrame& t, uint32_t timeMs);

struct ActiveProfile {
    std::string id = "general";
    std::string name = "General";
    uint8_t mode = 255;      // 0 car, 1 plane, 255 keep the phone's mode
    uint8_t reason = 1;      // 0 auto-detect, 1 manual, 2 game closed -> general
};

struct PhoneInfo {
    bool v2 = false;              // a HELLO was received on the current link
    Source source = Source::None;
    std::string appVersion, deviceName;
    uint32_t caps = 0;
    std::string ackedId;          // last profile the phone confirmed
    uint8_t ackResult = 0;
    bool heartbeat = false;       // a heartbeat arrived within the last 3 s
    uint16_t phoneRxRate = 0;     // feedback frames/s the phone receives
    uint16_t phoneLossPermille = 0;
    int pingMs = -1;              // round trip the phone measured, -1 unknown
    int p50Ms = -1, p95Ms = -1, p99Ms = -1;   // spread of the phone's last ~500 round trips (-1 unknown / older phone)
    double heartbeatAgeMs = -1;   // time since the last heartbeat, -1 none yet
};

class Hub {
public:
    TelemetryManager* telemetry = nullptr;   // set once at startup
    ForceFeedback* ffb = nullptr;
    TrustStore* trust = nullptr;             // phone pairing; null = feature off
    DeviceRegistry devices;                  // multi-device cockpit roles (off by default)
    OpenTrackOut head;                       // head tracking forwarded to OpenTrack (off unless the user enables it)
    // A phone just finished pairing (shown once in the activity log).
    void notePaired(const std::string& name) { std::lock_guard lock(mu_); paired_.push_back(name); }
    bool takePaired(std::string& name) { std::lock_guard lock(mu_); if (paired_.empty()) return false; name = paired_.front(); paired_.erase(paired_.begin()); return true; }
    void setActive(const ActiveProfile& p);
    ActiveProfile active(uint32_t* generation = nullptr);
    uint32_t generation() const { return gen_; }

    // KEYS payload for the phone (keysPayload() in Keyboard.h). Cheap to call often: only a change is sent at once.
    void setKeys(std::vector<uint8_t> payload);
    std::vector<uint8_t> keys(uint32_t& generation);

    PhoneInfo phone();
    // Called by sessions.
    void onHello(Source src, const std::string& app, const std::string& dev, uint32_t caps);
    void onAck(Source src, const std::string& id, uint8_t result);
    void onHeartbeat(Source src, uint16_t rx, uint16_t loss, int pingMs, int p50 = -1, int p95 = -1, int p99 = -1);
    std::atomic<uint64_t> feedbackFrames{0};   // feedback frames sent to the phone since start (Studio shows the rate)
    void onLinkClosed(Source src);

    // Screenshots: a session asks, the UI thread captures, sessions stream the result.
    struct Shot { uint32_t gen = 0; bool ok = false; std::string name; std::shared_ptr<const std::vector<uint8_t>> data; };
    void requestShot() { shotRequests_++; }
    bool takeShotRequest() { return shotRequests_.exchange(0) > 0; }
    void setShot(bool ok, const std::string& name, std::shared_ptr<const std::vector<uint8_t>> data);
    Shot shot();

private:
    using Clock = std::chrono::steady_clock;
    std::mutex mu_;
    ActiveProfile active_;
    std::atomic<uint32_t> gen_{1};
    PhoneInfo phone_;
    Clock::time_point lastHb_{};
    std::atomic<int> shotRequests_{0};
    Shot shot_;
    std::vector<uint8_t> keys_;
    uint32_t keysGen_ = 0;
    std::vector<std::string> paired_;
};

class Session {
public:
    Session(Hub& hub, InputState& state, Source src) : hub_(hub), state_(state), src_(src) {}
    void onMessage(const v2::Message& m);
    // Called right after an INPUT packet arrives: appends the frames to send back (feedback, hello, heartbeat, profile).
    void outgoing(std::vector<std::vector<uint8_t>>& out);
    void reset();   // link dropped / new phone
    bool v2() const { return v2_; }
    // A SIGNED_INPUT message: true and `out` filled only if the MAC and sequence check out.
    bool onSignedInput(const v2::Message& m, Packet& out);
    bool authenticated() const { return authed_; }
    const std::string& deviceName() const { return phoneName_; }
    // Hex of the key this session proved (empty until a signed packet verified): a device's stable identity when paired.
    std::string keyIdHex() const;

    // What this session may do. The default (everything) is the single-phone behaviour. The multi-device cockpit narrows it per role:
    // only the main device gets rumble, shows up as "the phone" in Studio, recovers taps in the main input, or takes screenshots.
    struct Policy { bool feedback = true, report = true, input = true, head = true, shots = true; };
    void setPolicy(const Policy& p) { policy_ = p; }
    const Policy& policy() const { return policy_; }
    // Tells the hub about this phone (name, version) once its role lets it speak for "the phone" (HELLO may have come earlier).
    void announce();

private:
    using Clock = std::chrono::steady_clock;
    Hub& hub_;
    InputState& state_;
    Source src_;
    Policy policy_;
    bool v2_ = false;
    bool helloPending_ = false;
    uint32_t caps_ = 0;
    uint32_t ackedGen_ = 0;
    uint16_t seq_ = 0;
    Clock::time_point start_ = Clock::now(), nextFeedback_{}, nextHeartbeat_{}, nextProfile_{}, nextTelemetry_{}, nextKeys_{};
    uint32_t sentKeysGen_ = 0;
    // screenshot transfer
    bool shotWanted_ = false;
    uint8_t shotId_ = 0;
    uint32_t shotAfterGen_ = 0;
    std::shared_ptr<const std::vector<uint8_t>> shotData_;
    std::deque<uint16_t> shotQueue_;
    Clock::time_point shotDeadline_{};
    ChunkPacer shotPacer_;
    Clock::time_point shotStart_{};   // when this transfer began (hard cap on its total length)
    int shotRounds_ = 0;            // retransmit requests served for this transfer (capped)
    // Newest sequence number seen from the phone: older or repeated messages are dropped (UDP can duplicate/reorder).
    uint16_t rxSeq_ = 0;
    bool haveRxSeq_ = false;
    // Pairing (SPEC-v2.md §2.10)
    bool authKnown_ = false;        // the phone named a key we know; signed input can be checked
    bool authed_ = false;           // a signed packet has verified on this session
    uint8_t keyId_[kKeyIdLen] = {};
    uint8_t pcNonce_[kNonceLen] = {};
    crypto::Digest key_{};
    bool pendingKey_ = false;       // the key being used is the not-yet-confirmed pairing code (wrong guesses are counted)
    std::string phoneName_, appName_;
    uint16_t lastSignedSeq_ = 0;
    bool haveSigned_ = false;
};

// Shared by both stream servers: splits bytes into v1 INPUT packets and v2 messages, resyncing on magic bytes.
class FrameSplitter {
public:
    template <class OnPacket, class OnMsg>
    void feed(const uint8_t* data, size_t len, OnPacket onPacket, OnMsg onMsg);
private:
    std::vector<uint8_t> buf_;
};

template <class OnPacket, class OnMsg>
void FrameSplitter::feed(const uint8_t* data, size_t len, OnPacket onPacket, OnMsg onMsg) {
    buf_.insert(buf_.end(), data, data + len);
    size_t i = 0;
    while (i < buf_.size()) {
        size_t left = buf_.size() - i;
        const uint8_t* p = buf_.data() + i;
        if (left < 2) break;
        if (p[0] == 0x56 && p[1] == 0x53) {            // 'V''S' INPUT
            if (left < kPacketSize) break;
            Packet pk;
            if (decode(p, kPacketSize, pk)) { onPacket(pk); i += kPacketSize; continue; }
        } else if (p[0] == 0x56 && p[1] == 0x4D) {     // 'V''M' v2 message
            v2::Message m;
            size_t used = 0;
            auto r = v2::parse(p, left, m, used);
            if (r == v2::Parse::NeedMore) break;
            if (r == v2::Parse::Ok) { onMsg(m); i += used; continue; }
        }
        ++i;   // noise or a bad frame: slide one byte
    }
    buf_.erase(buf_.begin(), buf_.begin() + i);
    if (buf_.size() > 4096) buf_.clear();   // never grow without bound on garbage
}

} // namespace vs

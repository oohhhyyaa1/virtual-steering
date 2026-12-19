#pragma once
// Latest input from whichever transport the phone is using, shared between threads.
#include "LoopProbe.h"
#include "Protocol.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

namespace vs {

enum class Source { None, WiFi, Usb, Bluetooth };
const char* sourceName(Source s);

struct Snapshot {
    Packet packet = neutralPacket();
    Source source = Source::None;
    bool live = false;          // a packet arrived within the failsafe window
    double packetsPerSec = 0;
    std::string peer;           // "192.168.1.20" / "USB" / "Bluetooth"
};

class InputState {
public:
    static constexpr int kRestartGap = 512;   // about 4 s of packets: a sequence jump back further than this means the phone restarted
    static constexpr auto kFailsafe = std::chrono::milliseconds(300);
    // Weak Wi-Fi often stalls for up to half a second; letting go of the wheel each time is worse than holding it.
    static constexpr auto kFailsafeWifi = std::chrono::milliseconds(700);

    // When packets stop, inputs are not all dropped at once: what could hurt first is cut first.
    //  - buttons, gas (car), shooter triggers/movement/aim: released after kFastCut (or the link window if shorter);
    //  - steering, roll, plane throttle, brake: held for the full link window (a weak-Wi-Fi stall must not let go of
    //    the wheel), then eased to center over kRamp instead of snapping, so the car or plane stays controllable.
    // Past window + kRamp everything is neutral.
    static constexpr auto kFastCut = std::chrono::milliseconds(250);
    static constexpr auto kRamp = std::chrono::milliseconds(150);
    static void failsafeShape(Packet& p, std::chrono::milliseconds age, std::chrono::milliseconds window);

    // Called by transport threads for every decoded packet.
    void submit(const Packet& p, Source src, const std::string& peer);
    // Called by the output loop / UI. Returns a neutral packet when the link is stale.
    Snapshot snapshot();

    // Rumble from the game (ViGEm callback thread).
    void setRumble(uint8_t large, uint8_t small) { rumbleLarge_ = large; rumbleSmall_ = small; }
    uint8_t rumbleLarge() const { return rumbleLarge_; }
    uint8_t rumbleSmall() const { return rumbleSmall_; }
    // What a transport should send back to the phone. False if `src` isn't the live link.
    bool feedback(Source src, Feedback& out);
    // Diagnostics: packets/s and packets lost (seq gaps) per thousand, both over the last second.
    double rate() { std::lock_guard lock(mu_); return rate_; }
    uint16_t lossPermille() const { return lossPermille_; }
    // Link quality as the PC sees it. Jitter = how unevenly packets arrive (mean absolute deviation of the gap between
    // packets, in ms; a steady 120 Hz stream is near 0, a weak Wi-Fi link is several ms). Age = time since the last packet.
    struct Diag { double jitterMs = 0, meanGapMs = 0, lastPacketAgeMs = -1; double uptimeSec = 0; uint64_t packets = 0; };
    Diag diag();
    LoopProbe outputLoop;   // timing of the output loop (the thread that feeds the virtual controller); see Diagnostics

    // Protocol v2 PRESS_COUNTS: the phone's running count of presses per button (mod 256), taken right after packet `seq`.
    // Replaces the 1-bit parity guess for phones that send it: any number of lost taps is recovered exactly.
    static constexpr int kSignals = 16;
    void onPressCounts(Source src, uint16_t seq, const uint8_t (&counts)[kSignals]);
    void resetPressCounts(Source src);   // new conversation with the phone: its counters start over

    // Multi-device cockpit (SPEC-v2.md 2.21): a button panel's buttons, held for as long as its device keeps sending. Each panel has its own
    // slot; a slot that falls silent for kPanelFresh, or is cleared, lets go at once. Panel buttons are added to the main device's buttons
    // and never touch its sticks, pedals or tap recovery.
    static constexpr int kPanelSlots = 4;
    static constexpr auto kPanelFresh = std::chrono::milliseconds(250);
    void submitPanel(int slot, uint32_t buttons);
    void clearPanel(int slot);

private:
    using Clock = std::chrono::steady_clock;
    // Taps whose packets were all lost: noticed through Packet::presses and played back for the game.
    struct Replay { int presses = 0; bool on = false; Clock::time_point until{}; };
    static uint32_t signals(const Packet& p);   // what is down, in the bit order of Packet::presses
    void noticeLost(const Packet& prev, const Packet& next);
    void applyReplay(Packet& p, Clock::time_point now);
    Replay replay_[16];
    // Press counters (see onPressCounts). obs_ = rising edges seen in received packets since the last reconcile.
    struct Pending { bool has = false; uint16_t seq = 0; uint8_t c[kSignals] = {}; };
    void reconcile(uint32_t prevSig, uint32_t nextSig, const uint8_t (&c)[kSignals], Clock::time_point now);
    void clearCounts() { counted_ = haveBase_ = false; pend_ = Pending{}; for (auto& o : obs_) o = 0; }
    bool counted_ = false;    // this phone sends counters: parity replay is off
    bool haveBase_ = false;
    uint8_t base_[kSignals] = {};
    int obs_[kSignals] = {};
    Pending pend_;

    struct PanelSlot { uint32_t buttons = 0; Clock::time_point at{}; bool active = false; };
    PanelSlot panel_[kPanelSlots];

    std::atomic<int> readersWaiting_{0};   // output-loop / UI readers waiting for mu_: writers step aside (reader priority)

    auto failsafe() const { return source_ == Source::WiFi ? kFailsafeWifi : kFailsafe; }
    std::mutex mu_;
    Packet last_ = neutralPacket();
    Source source_ = Source::None;
    std::string peer_;
    Clock::time_point lastTime_{};
    bool haveSeq_ = false;
    Clock::time_point rateStart_ = Clock::now();
    int rateCount_ = 0;
    double rate_ = 0;
    double gapMean_ = 0, gapDev_ = 0;           // EWMA of the gap between packets and of its deviation (ms)
    Clock::time_point liveSince_{};
    uint64_t totalPackets_ = 0;
    int lostCount_ = 0, lossRecv_ = 0;
    Clock::time_point lossStart_ = Clock::now();
    std::atomic<uint16_t> lossPermille_{0};
    std::atomic<uint8_t> rumbleLarge_{0};
    std::atomic<uint8_t> rumbleSmall_{0};
};

} // namespace vs

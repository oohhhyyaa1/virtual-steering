#pragma once
// Latest input from whichever transport the phone is using, shared between threads.
#include "Protocol.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>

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
    static constexpr auto kFailsafe = std::chrono::milliseconds(300);
    // Weak Wi-Fi often stalls for up to half a second; letting go of the wheel each time is worse than holding it.
    static constexpr auto kFailsafeWifi = std::chrono::milliseconds(700);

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

private:
    using Clock = std::chrono::steady_clock;
    // Taps whose packets were all lost: noticed through Packet::presses and played back for the game.
    struct Replay { int presses = 0; bool on = false; Clock::time_point until{}; };
    static uint32_t signals(const Packet& p);   // what is down, in the bit order of Packet::presses
    void noticeLost(const Packet& prev, const Packet& next);
    void applyReplay(Packet& p, Clock::time_point now);
    Replay replay_[16];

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
    int lostCount_ = 0, lossRecv_ = 0;
    Clock::time_point lossStart_ = Clock::now();
    std::atomic<uint16_t> lossPermille_{0};
    std::atomic<uint8_t> rumbleLarge_{0};
    std::atomic<uint8_t> rumbleSmall_{0};
};

} // namespace vs

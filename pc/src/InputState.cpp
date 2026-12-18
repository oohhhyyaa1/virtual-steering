#include "InputState.h"

namespace vs {

static constexpr auto kReplayPress = std::chrono::milliseconds(50);   // long enough for any game to see
static constexpr auto kReplayGap = std::chrono::milliseconds(35);

const char* sourceName(Source s) {
    switch (s) {
    case Source::WiFi: return "Wi-Fi";
    case Source::Usb: return "USB";
    case Source::Bluetooth: return "Bluetooth";
    default: return "none";
    }
}

uint32_t InputState::signals(const Packet& p) {
    uint32_t s = p.buttons & 0x3FFF;
    if (p.mode == 2) s |= (p.brake > 0x8000 ? 1u << 14 : 0) | (p.throttle > 0x8000 ? 1u << 15 : 0);
    return s;
}

// Each press flips the button's bit in Packet::presses. Comparing two received packets tells what happened between them.
void InputState::noticeLost(const Packet& prev, const Packet& next) {
    if (prev.mode != next.mode) return;
    const uint32_t was = signals(prev), is = signals(next), flipped = prev.presses ^ next.presses;
    if (!flipped) return;   // also every packet of an older phone
    auto now = Clock::now();
    for (int i = 0; i < 16; ++i) {
        const uint32_t b = 1u << i;
        if (!(flipped & b)) continue;
        Replay& r = replay_[i];
        if (!(is & b)) {                       // up now, but it was pressed in between
            if (r.presses < 3) ++r.presses;
            if (was & b) { r.on = false; r.until = now + kReplayGap; }   // the last press ended first
        } else if (was & b) {                  // still down, but released and pressed again in between
            r.on = false; r.until = now + kReplayGap;
        }                                      // up before, down now: a normal press
    }
}

void InputState::applyReplay(Packet& p, Clock::time_point now) {
    for (int i = 0; i < 16; ++i) {
        Replay& r = replay_[i];
        if (now >= r.until) {
            if (r.on) { r.on = false; r.until = now + kReplayGap; }
            else if (r.presses > 0) { --r.presses; r.on = true; r.until = now + kReplayPress; }
            else continue;
        }
        const uint32_t b = 1u << i;
        if (i < 14) p.buttons = r.on ? p.buttons | b : p.buttons & ~b;
        else (i == 14 ? p.brake : p.throttle) = r.on ? 0xFFFF : 0;
    }
}

void InputState::submit(const Packet& p, Source src, const std::string& peer) {
    std::lock_guard lock(mu_);
    auto now = Clock::now();
    bool fresh = !haveSeq_ || (now - lastTime_) > failsafe() || src != source_;
    // Drop out-of-order datagrams (UDP can reorder); accept anything after a gap or a source switch.
    if (!fresh && static_cast<int16_t>(p.seq - last_.seq) <= 0) return;
    if (!fresh) {
        int gap = static_cast<int16_t>(p.seq - last_.seq) - 1;
        if (gap > 0 && gap < 500) lostCount_ += gap;
    }
    if (!fresh) noticeLost(last_, p);
    else for (auto& r : replay_) r = Replay{};
    ++lossRecv_;
    if (now - lossStart_ >= std::chrono::seconds(1)) {
        int total = lossRecv_ + lostCount_;
        lossPermille_ = static_cast<uint16_t>(total ? lostCount_ * 1000 / total : 0);
        lostCount_ = lossRecv_ = 0;
        lossStart_ = now;
    }
    last_ = p;
    source_ = src;
    peer_ = peer;
    lastTime_ = now;
    haveSeq_ = true;
    ++rateCount_;
}

bool InputState::feedback(Source src, Feedback& out) {
    std::lock_guard lock(mu_);
    if (!haveSeq_ || src != source_ || (Clock::now() - lastTime_) > failsafe()) return false;
    out = Feedback{};
    out.largeMotor = rumbleLarge_;
    out.smallMotor = rumbleSmall_;
    out.echoSeq = last_.seq;
    return true;
}

Snapshot InputState::snapshot() {
    std::lock_guard lock(mu_);
    auto now = Clock::now();
    double secs = std::chrono::duration<double>(now - rateStart_).count();
    if (secs >= 1.0) {
        rate_ = rateCount_ / secs;
        rateCount_ = 0;
        rateStart_ = now;
    }
    Snapshot s;
    s.live = haveSeq_ && (now - lastTime_) <= failsafe();
    if (s.live) {
        s.packet = last_;
        applyReplay(s.packet, now);
        s.source = source_;
        s.peer = peer_;
    } else {
        s.packet.mode = last_.mode;  // keep showing the last mode, everything else neutral
    }
    s.packetsPerSec = rate_;
    return s;
}

} // namespace vs

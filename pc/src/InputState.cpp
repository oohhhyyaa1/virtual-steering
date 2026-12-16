#include "InputState.h"

namespace vs {

const char* sourceName(Source s) {
    switch (s) {
    case Source::WiFi: return "Wi-Fi";
    case Source::Usb: return "USB";
    case Source::Bluetooth: return "Bluetooth";
    default: return "none";
    }
}

void InputState::submit(const Packet& p, Source src, const std::string& peer) {
    std::lock_guard lock(mu_);
    auto now = Clock::now();
    bool fresh = !haveSeq_ || (now - lastTime_) > kFailsafe || src != source_;
    // Drop out-of-order datagrams (UDP can reorder); accept anything after a gap or a source switch.
    if (!fresh && static_cast<int16_t>(p.seq - last_.seq) <= 0) return;
    if (!fresh) {
        int gap = static_cast<int16_t>(p.seq - last_.seq) - 1;
        if (gap > 0 && gap < 500) lostCount_ += gap;
    }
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
    if (!haveSeq_ || src != source_ || (Clock::now() - lastTime_) > kFailsafe) return false;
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
    s.live = haveSeq_ && (now - lastTime_) <= kFailsafe;
    if (s.live) {
        s.packet = last_;
        s.source = source_;
        s.peer = peer_;
    } else {
        s.packet.mode = last_.mode;  // keep showing the last mode, everything else neutral
    }
    s.packetsPerSec = rate_;
    return s;
}

} // namespace vs

#include "InputState.h"

#include <algorithm>
#include <iterator>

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
            if (r.presses < 8) ++r.presses;
            if (was & b) { r.on = false; r.until = now + kReplayGap; }   // the last press ended first
        } else if (was & b) {                  // still down, but released and pressed again in between
            r.on = false; r.until = now + kReplayGap;
        }                                      // up before, down now: a normal press
    }
}

// Counters are cumulative, so a lost or repeated message changes nothing. Taps the phone counted that never showed up
// as a rising edge in a received packet are the missed ones; play each back once.
void InputState::reconcile(uint32_t prevSig, uint32_t nextSig, const uint8_t (&c)[kSignals], Clock::time_point now) {
    for (int i = 0; i < kSignals; ++i) {
        const uint32_t b = 1u << i;
        int delta = static_cast<uint8_t>(c[i] - base_[i]);
        if (delta >= 128) delta = 0;   // counter went backwards: a stale message, not 200+ presses
        int missed = delta - obs_[i];
        base_[i] = c[i];
        obs_[i] = 0;
        if (missed <= 0) continue;
        Replay& r = replay_[i];
        // Held before and now: it must have been released in between, so the press that is down right now is one of the
        // missed ones and the live packets already play it. Only a gap (release) is needed before it.
        const int replays = ((prevSig & nextSig) & b) ? missed - 1 : missed;
        r.presses = std::min(8, r.presses + replays);
        if ((prevSig | nextSig) & b) { r.on = false; r.until = now + kReplayGap; }   // release first, so the game sees a new press
    }
}

void InputState::onPressCounts(Source src, uint16_t seq, const uint8_t (&counts)[kSignals]) {
    std::lock_guard lock(mu_);
    if (!haveSeq_ || src != source_) return;
    counted_ = true;
    if (!haveBase_) {   // first message of this conversation: just the starting point
        std::copy(std::begin(counts), std::end(counts), base_);
        for (auto& o : obs_) o = 0;
        haveBase_ = true;
        return;
    }
    const int16_t ahead = static_cast<int16_t>(seq - last_.seq);
    if (ahead < 0) return;   // describes a moment we have already passed; the next repeat covers it (counters are cumulative)
    if (ahead == 0) { const uint32_t s = signals(last_); reconcile(s, s, counts, Clock::now()); return; }
    pend_.has = true; pend_.seq = seq;   // its packet has not arrived yet: settle when it does
    std::copy(std::begin(counts), std::end(counts), pend_.c);
}

void InputState::resetPressCounts(Source src) {
    std::lock_guard lock(mu_);
    if (src == source_) clearCounts();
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

void InputState::failsafeShape(Packet& p, std::chrono::milliseconds age, std::chrono::milliseconds window) {
    using ms = std::chrono::milliseconds;
    if (age <= ms(0)) return;
    const ms fast = std::min<ms>(window, kFastCut);
    const bool shooter = p.mode == 2, plane = p.mode == 1;
    if (age > fast) {
        p.buttons = 0;
        if (!plane) p.throttle = 0;          // car gas / shooter trigger. The plane's throttle is a lever: it stays.
        if (shooter) p.brake = 0;            // ADS trigger
    }
    // Axes ease out after their limit: fast for shooter movement and aim, the full window for wheel and flight stick.
    const ms limit = shooter ? fast : window;
    float k = 1.f;
    if (age > limit) k = std::max(0.f, 1.f - static_cast<float>((age - limit).count()) / static_cast<float>(kRamp.count()));
    if (k < 1.f) {
        auto scale = [k](int16_t& v) { v = static_cast<int16_t>(v * k); };
        scale(p.steer); scale(p.pitch); scale(p.rudder); scale(p.aimY);
    }
    if (age > window + kRamp) { p.throttle = 0; p.brake = 0; p.buttons = 0; }
}

void InputState::submit(const Packet& p, Source src, const std::string& peer) {
    // Reader priority (see snapshot()): never hold the lock against a waiting output loop.
    while (readersWaiting_.load(std::memory_order_acquire) > 0) std::this_thread::yield();
    std::lock_guard lock(mu_);
    auto now = Clock::now();
    bool fresh = !haveSeq_ || (now - lastTime_) > failsafe() || src != source_;
    // A phone that restarts starts its counter again at 0 while we still remember the old one: a jump back of more than
    // kRestartGap is a new stream, not a late datagram (UDP reorders by a few packets, never by hundreds). Without this its
    // input would be ignored until its counter passed the old one.
    if (!fresh && static_cast<int16_t>(p.seq - last_.seq) < -kRestartGap) fresh = true;
    // Drop out-of-order datagrams (UDP can reorder); accept anything after a gap or a source switch.
    if (!fresh && static_cast<int16_t>(p.seq - last_.seq) <= 0) return;
    if (!fresh) {
        int gap = static_cast<int16_t>(p.seq - last_.seq) - 1;
        if (gap > 0 && gap < 500) lostCount_ += gap;
    }
    if (fresh) {
        liveSince_ = now; gapMean_ = gapDev_ = 0;
    } else {
        const double gap = std::chrono::duration<double, std::milli>(now - lastTime_).count();
        if (gapMean_ == 0) gapMean_ = gap;
        gapDev_ += (std::abs(gap - gapMean_) - gapDev_) / 16.0;   // same smoothing as RFC 3550's interarrival jitter
        gapMean_ += (gap - gapMean_) / 16.0;
    }
    ++totalPackets_;
    if (fresh) {
        for (auto& r : replay_) r = Replay{};
        // Same phone after a stall: counters carry on, but taps from before the stall must not be replayed now,
        // so take the next counter message as the new starting point. A different source starts from scratch.
        const bool switched = src != source_ || !haveSeq_;
        if (switched) counted_ = false;
        haveBase_ = false; pend_ = Pending{}; for (auto& o : obs_) o = 0;
    } else if (counted_) {
        if (pend_.has && static_cast<int16_t>(p.seq - pend_.seq) > 0)   // its packet never came: settle with what we saw
            { reconcile(signals(last_), signals(p), pend_.c, now); pend_.has = false; }
        if (haveBase_) {
            const uint32_t was = signals(last_), is = signals(p);
            for (int i = 0; i < kSignals; ++i) if ((is & ~was) & (1u << i)) ++obs_[i];
        }
        if (pend_.has && p.seq == pend_.seq) { reconcile(signals(last_), signals(p), pend_.c, now); pend_.has = false; }
    } else noticeLost(last_, p);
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

InputState::Diag InputState::diag() {
    std::lock_guard lock(mu_);
    Diag d;
    d.jitterMs = gapDev_; d.meanGapMs = gapMean_; d.packets = totalPackets_;
    if (haveSeq_) {
        const auto now = Clock::now();
        d.lastPacketAgeMs = std::chrono::duration<double, std::milli>(now - lastTime_).count();
        if (now - lastTime_ <= failsafe()) d.uptimeSec = std::chrono::duration<double>(now - liveSince_).count();
    }
    return d;
}

Snapshot InputState::snapshot() {
    // The output loop must never wait long behind the network thread. A mutex is not fair: with a flood of packets the lock goes
    // straight back to the writer and a reader can starve (measured up to 5 ms here and 200 ms on a 2-core CI runner).
    // So readers announce themselves, and submit() steps aside while one is waiting: the wait is one short critical section.
    readersWaiting_.fetch_add(1, std::memory_order_acq_rel);
    std::unique_lock lock(mu_);
    readersWaiting_.fetch_sub(1, std::memory_order_acq_rel);
    auto now = Clock::now();
    double secs = std::chrono::duration<double>(now - rateStart_).count();
    if (secs >= 1.0) {
        rate_ = rateCount_ / secs;
        rateCount_ = 0;
        rateStart_ = now;
    }
    Snapshot s;
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTime_);
    const auto window = std::chrono::duration_cast<std::chrono::milliseconds>(failsafe());
    s.live = haveSeq_ && age <= window;
    if (haveSeq_ && age <= window + kRamp) {
        s.packet = last_;
        if (s.live) {
            applyReplay(s.packet, now);
            s.source = source_;
            s.peer = peer_;
        }
        failsafeShape(s.packet, age, window);
    } else {
        s.packet.mode = last_.mode;  // keep showing the last mode, everything else neutral
    }
    s.packetsPerSec = rate_;
    for (const auto& ps : panel_)                                     // button panels (multi-device cockpit)
        if (ps.active && now - ps.at <= kPanelFresh) s.packet.buttons |= ps.buttons;
    return s;
}

void InputState::submitPanel(int slot, uint32_t buttons) {
    if (slot < 0 || slot >= kPanelSlots) return;
    std::lock_guard lock(mu_);
    panel_[slot].buttons = buttons; panel_[slot].at = Clock::now(); panel_[slot].active = true;
}

void InputState::clearPanel(int slot) {
    if (slot < 0 || slot >= kPanelSlots) return;
    std::lock_guard lock(mu_);
    panel_[slot] = PanelSlot{};
}

} // namespace vs

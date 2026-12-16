#include "net/Session.h"

namespace vs {

// ---------- Hub ----------
void Hub::setActive(const ActiveProfile& p) {
    std::lock_guard lock(mu_);
    active_ = p;
    ++gen_;
}

ActiveProfile Hub::active(uint32_t* generation) {
    std::lock_guard lock(mu_);
    if (generation) *generation = gen_;
    return active_;
}

PhoneInfo Hub::phone() {
    std::lock_guard lock(mu_);
    PhoneInfo p = phone_;
    p.heartbeat = p.v2 && (Clock::now() - lastHb_) < std::chrono::seconds(3);
    return p;
}

void Hub::onHello(Source src, const std::string& app, const std::string& dev, uint32_t caps) {
    std::lock_guard lock(mu_);
    phone_ = PhoneInfo{};
    phone_.v2 = true;
    phone_.source = src;
    phone_.appVersion = app;
    phone_.deviceName = dev;
    phone_.caps = caps;
}

void Hub::onAck(Source src, const std::string& id, uint8_t result) {
    std::lock_guard lock(mu_);
    if (phone_.source != src) return;
    phone_.ackedId = id;
    phone_.ackResult = result;
}

void Hub::onHeartbeat(Source src, uint16_t rx, uint16_t loss) {
    std::lock_guard lock(mu_);
    if (phone_.source != src) return;
    phone_.phoneRxRate = rx;
    phone_.phoneLossPermille = loss;
    lastHb_ = Clock::now();
}

void Hub::onLinkClosed(Source src) {
    std::lock_guard lock(mu_);
    if (phone_.source == src) phone_ = PhoneInfo{};
}

// ---------- Session ----------
void Session::reset() {
    if (v2_) hub_.onLinkClosed(src_);
    v2_ = helloPending_ = false;
    caps_ = 0;
    ackedGen_ = 0;
    nextFeedback_ = nextHeartbeat_ = nextProfile_ = {};
}

void Session::onMessage(const v2::Message& m) {
    v2::Reader r(m.payload, m.length);
    switch (m.type) {
    case v2::Hello: {
        uint8_t ver = r.u8();
        uint8_t role = r.u8();
        uint32_t caps = r.u32();
        std::string app = r.str(), dev = r.str();
        if (!r.ok() || ver < 2 || role != 0) return;
        v2_ = true;
        caps_ = caps & v2::kPcCaps;
        helloPending_ = true;
        ackedGen_ = 0;               // (re)send the active profile
        nextProfile_ = {};
        hub_.onHello(src_, app, dev, caps_);
        break;
    }
    case v2::ProfileAck: {
        std::string id = r.str();
        uint8_t result = r.u8();
        if (!r.ok()) return;
        uint32_t gen;
        ActiveProfile a = hub_.active(&gen);
        if (id == a.id) ackedGen_ = gen;
        hub_.onAck(src_, id, result);
        break;
    }
    case v2::Heartbeat: {
        r.u32();
        uint16_t rx = r.u16(), loss = r.u16();
        if (r.ok()) hub_.onHeartbeat(src_, rx, loss);
        break;
    }
    default: break;   // unknown types are ignored (forward compatibility)
    }
}

void Session::outgoing(std::vector<std::vector<uint8_t>>& out) {
    auto now = Clock::now();
    if (helloPending_) {
        helloPending_ = false;
        v2::Writer w;
        w.u8(v2::kProtoVersion).u8(1).u32(v2::kPcCaps).str("2.0.0").str("PC");
        out.push_back(v2::frame(v2::Hello, seq_++, w.bytes()));
    }

    // Feedback: v2 phones get FEEDBACK2 at up to 100 Hz, v1 phones the old 8-byte frame at 25 Hz.
    bool fb2 = v2_ && (caps_ & v2::CapFeedback2);
    if (now >= nextFeedback_) {
        Feedback fb;
        if (state_.feedback(src_, fb)) {
            nextFeedback_ = now + std::chrono::milliseconds(fb2 ? 10 : 40);
            if (fb2) {
                int mixed = fb.largeMotor > fb.smallMotor * 7 / 10 ? fb.largeMotor : fb.smallMotor * 7 / 10;
                v2::Writer w;
                w.u16(fb.echoSeq).u8(fb.largeMotor).u8(fb.smallMotor).u8(static_cast<uint8_t>(mixed)).u8(0).u16(160);
                out.push_back(v2::frame(v2::Feedback2, seq_++, w.bytes()));
            } else {
                const auto* b = reinterpret_cast<const uint8_t*>(&fb);
                out.emplace_back(b, b + sizeof fb);
            }
        }
    }
    if (!v2_) return;

    if ((caps_ & v2::CapHeartbeat) && now >= nextHeartbeat_) {
        nextHeartbeat_ = now + std::chrono::seconds(1);
        auto up = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_).count();
        v2::Writer w;
        w.u32(static_cast<uint32_t>(up)).u16(static_cast<uint16_t>(state_.rate())).u16(state_.lossPermille());
        out.push_back(v2::frame(v2::Heartbeat, seq_++, w.bytes()));
    }

    if (caps_ & v2::CapProfile) {
        uint32_t gen;
        ActiveProfile a = hub_.active(&gen);
        if (gen != ackedGen_ && now >= nextProfile_) {
            nextProfile_ = now + std::chrono::seconds(1);
            v2::Writer w;
            w.str(a.id).str(a.name).u8(a.mode).u8(a.reason);
            out.push_back(v2::frame(v2::Profile, seq_++, w.bytes(), 1));
        }
    }
}

} // namespace vs

#include "net/Session.h"
#include "Version.h"

#include <algorithm>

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
    if (lastHb_ != Clock::time_point{}) p.heartbeatAgeMs = std::chrono::duration<double, std::milli>(Clock::now() - lastHb_).count();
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

void Hub::onHeartbeat(Source src, uint16_t rx, uint16_t loss, int pingMs, int p50, int p95, int p99) {
    std::lock_guard lock(mu_);
    if (phone_.source != src) return;
    phone_.phoneRxRate = rx;
    phone_.phoneLossPermille = loss;
    phone_.pingMs = pingMs;
    phone_.p50Ms = p50; phone_.p95Ms = p95; phone_.p99Ms = p99;
    lastHb_ = Clock::now();
}

void Hub::onLinkClosed(Source src) {
    std::lock_guard lock(mu_);
    if (phone_.source == src) phone_ = PhoneInfo{};
}

void Hub::setShot(bool ok, const std::string& name, std::shared_ptr<const std::vector<uint8_t>> data) {
    std::lock_guard lock(mu_);
    shot_.gen++;
    shot_.ok = ok; shot_.name = name; shot_.data = std::move(data);
}
Hub::Shot Hub::shot() {
    std::lock_guard lock(mu_);
    return shot_;
}

void Hub::setKeys(std::vector<uint8_t> payload) {
    std::lock_guard lock(mu_);
    if (payload == keys_) return;
    keys_ = std::move(payload);
    ++keysGen_;
}
std::vector<uint8_t> Hub::keys(uint32_t& generation) {
    std::lock_guard lock(mu_);
    generation = keysGen_;
    return keys_;
}

// ---------- Session ----------
void Session::announce() {
    if (!v2_) return;
    if (policy_.report) hub_.onHello(src_, appName_, phoneName_, caps_);
    if (policy_.input) state_.resetPressCounts(src_);
}

std::string Session::keyIdHex() const {
    if (!authed_) return {};
    static const char* h = "0123456789abcdef"; std::string o;
    for (uint8_t b : keyId_) { o += h[b >> 4]; o += h[b & 15]; }
    return o;
}

void Session::reset() {
    if (v2_ && policy_.report) hub_.onLinkClosed(src_);
    if (v2_ && policy_.input) state_.resetPressCounts(src_);
    v2_ = helloPending_ = false;
    caps_ = 0;
    ackedGen_ = 0;
    haveRxSeq_ = false;
    authKnown_ = authed_ = haveSigned_ = false;
    nextFeedback_ = nextHeartbeat_ = nextProfile_ = nextKeys_ = {};
    sentKeysGen_ = 0;
}

void Session::onMessage(const v2::Message& m) {
    // HELLO starts a new conversation (the phone's counter may have restarted), so it always rebases. Everything else
    // must be newer than the last message (16-bit wraparound safe); an old duplicate must not re-send a screenshot
    // chunk, move the retransmit deadline or reset profile state.
    if (m.type == v2::Hello || !haveRxSeq_) { rxSeq_ = m.seq; haveRxSeq_ = true; }
    else {
        if (static_cast<int16_t>(m.seq - rxSeq_) <= 0) return;
        rxSeq_ = m.seq;
    }
    v2::Reader r(m.payload, m.length);
    switch (m.type) {
    case v2::Hello: {
        uint8_t ver = r.u8();
        uint8_t role = r.u8();
        uint32_t caps = r.u32();
        std::string app = r.str(), dev = r.str();
        if (!r.ok() || ver < 2 || role != 0) return;
        v2::Reader tail = r;   // optional trailer from pairing-capable phones: u8 hasAuth, keyId[4], nonce[16]
        v2_ = true;
        caps_ = caps & v2::kPcCaps;
        if (!hub_.trust) caps_ &= ~v2::CapAuth;
        authKnown_ = authed_ = haveSigned_ = pendingKey_ = false;
        phoneName_ = dev; appName_ = app;
        if ((caps_ & v2::CapAuth) && tail.u8() == 1) {
            uint8_t nonce[kNonceLen];
            for (auto& b : keyId_) b = tail.u8();
            for (auto& b : nonce) b = tail.u8();
            uint8_t secret[kSecretLen];
            if (tail.ok() && hub_.trust->lookup(keyId_, secret, &pendingKey_) && crypto::randomBytes(pcNonce_, kNonceLen)) {
                key_ = sessionKey(secret, nonce, pcNonce_);
                authKnown_ = true;
            }
        }
        helloPending_ = true;
        ackedGen_ = 0;               // (re)send the active profile
        if (policy_.input) state_.resetPressCounts(src_);
        nextProfile_ = nextKeys_ = {};
        if (policy_.report) hub_.onHello(src_, app, dev, caps_);
        break;
    }
    case v2::ProfileAck: {
        std::string id = r.str();
        uint8_t result = r.u8();
        if (!r.ok()) return;
        uint32_t gen;
        ActiveProfile a = hub_.active(&gen);
        if (id == a.id) ackedGen_ = gen;
        if (policy_.report) hub_.onAck(src_, id, result);
        break;
    }
    case v2::Heartbeat: {
        r.u32();
        uint16_t rx = r.u16(), loss = r.u16();
        if (!r.ok()) return;
        uint16_t ping = r.u16();   // optional: phones from 2.0 add their measured ping
        const bool havePing = r.ok();
        uint16_t q50 = r.u16(), q95 = r.u16(), q99 = r.u16();   // optional: newer phones add the round-trip spread
        const bool haveQ = havePing && r.ok();
        auto ms = [](uint16_t v) { return v == 0xFFFF ? -1 : static_cast<int>(v); };
        if (policy_.report) hub_.onHeartbeat(src_, rx, loss, havePing && ping != 0xFFFF ? ping : -1, haveQ ? ms(q50) : -1, haveQ ? ms(q95) : -1, haveQ ? ms(q99) : -1);
        break;
    }
    case v2::PressCounts: {   // u16 seq of the packet it follows, u8 n (=16), n counters
        uint16_t seq = r.u16();
        uint8_t n = r.u8();
        uint8_t c[InputState::kSignals];
        if (!policy_.input || !r.ok() || !v2_ || !(caps_ & v2::CapPressCounts) || n != InputState::kSignals) return;
        for (auto& v : c) v = r.u8();
        if (!r.ok()) return;
        state_.onPressCounts(src_, seq, c);
        break;
    }
    case v2::HeadPose: {   // u8 flags (bit 0 = tracking valid), f32 yaw, f32 pitch, f32 roll (degrees)
        uint8_t fl = r.u8(); float y = r.f32(), p = r.f32(), ro = r.f32();
        if (!policy_.head || !r.ok() || !v2_ || !(caps_ & v2::CapHeadTracking)) return;
        if (hub_.trust && hub_.trust->requirePairing() && !authed_) return;     // an unpaired device must not move the user's view
        hub_.head.onPose((fl & 1) != 0, y, p, ro);
        break;
    }
    case v2::ShotRequest: {
        uint8_t id = r.u8();
        if (!policy_.shots || !r.ok() || !v2_) return;
        if (hub_.trust && hub_.trust->requirePairing() && !authed_) return;   // screenshots of the PC need a paired phone
        shotId_ = id;
        shotWanted_ = true;
        shotAfterGen_ = hub_.shot().gen;
        shotData_.reset();
        shotQueue_.clear();
        shotRounds_ = 0;
        shotStart_ = Clock::now();
        shotPacer_.setRate(src_ == Source::Bluetooth ? ChunkPacer::kBluetooth : src_ == Source::Usb ? ChunkPacer::kUsb : ChunkPacer::kWifi);
        shotPacer_.reset();
        shotDeadline_ = Clock::now() + std::chrono::seconds(20);
        hub_.requestShot();
        break;
    }
    case v2::ShotNeed: {
        uint8_t id = r.u8();
        uint16_t n = r.u16();
        if (!r.ok() || id != shotId_ || !shotData_) return;
        if (n == 0) { shotData_.reset(); shotQueue_.clear(); return; }   // phone has it all
        if (++shotRounds_ > 30) { shotData_.reset(); shotQueue_.clear(); return; }   // give up: a lossy link must not retry forever
        size_t chunks = (shotData_->size() + v2::kShotChunk - 1) / v2::kShotChunk;
        for (uint16_t k = 0; k < n && k < 400; ++k) {
            uint16_t idx = r.u16();
            if (!r.ok()) break;
            if (idx < chunks) shotQueue_.push_back(idx);
        }
        shotDeadline_ = Clock::now() + std::chrono::seconds(20);
        break;
    }
    default: break;   // unknown types are ignored (forward compatibility)
    }
}

bool Session::onSignedInput(const v2::Message& m, Packet& out) {
    if (!v2_ || !authKnown_ || m.length != kPacketSize + kMacLen || !decode(m.payload, kPacketSize, out)) return false;
    uint8_t mac[kMacLen];
    inputMac(key_, m.payload, kPacketSize, mac);
    if (!crypto::equalConstantTime(mac, m.payload + kPacketSize, kMacLen)) {
        if (pendingKey_ && !authed_) hub_.trust->noteFailure();   // someone is guessing the pairing code
        return false;
    }
    // The phone's packet counter only moves forward within a session: a recorded packet cannot be played again.
    if (haveSigned_ && static_cast<int16_t>(out.seq - lastSignedSeq_) <= 0) return false;
    lastSignedSeq_ = out.seq;
    haveSigned_ = true;
    if (!authed_) {
        authed_ = true;
        if (hub_.trust->confirm(keyId_, phoneName_)) hub_.notePaired(phoneName_);   // first proof of a pending code
    }
    return true;
}

void Session::outgoing(std::vector<std::vector<uint8_t>>& out) {
    auto now = Clock::now();
    if (helloPending_) {
        helloPending_ = false;
        v2::Writer w;
        w.u8(v2::kProtoVersion).u8(1).u32(hub_.trust ? v2::kPcCaps : (v2::kPcCaps & ~v2::CapAuth)).str(VS_VERSION).str("PC");
        if (hub_.trust) {   // trailer for pairing-capable phones: u8 flags (bit0 key known, bit1 pairing required), pcNonce[16]
            uint8_t salt[kPairSaltLen];
            const bool pairing = hub_.trust->pendingSalt(salt);   // a pairing code is showing: a phone that has no key yet may ask for the salt
            w.u8((authKnown_ ? 1 : 0) | (hub_.trust->requirePairing() ? 2 : 0) | (pairing ? 4 : 0));
            for (auto b : pcNonce_) w.u8(b);
            if (pairing) for (auto b : salt) w.u8(b);
        }
        out.push_back(v2::frame(v2::Hello, seq_++, w.bytes()));
    }

    // Until a phone has proved itself, a PC that requires pairing says only HELLO (so the phone can learn the pairing salt):
    // no telemetry, key names, profile or heartbeat go to a stranger.
    if (hub_.trust && hub_.trust->requirePairing() && !authed_) return;

    // Feedback: v2 phones get FEEDBACK2 at up to 100 Hz, v1 phones the old 8-byte frame at 25 Hz.
    bool fb2 = v2_ && (caps_ & v2::CapFeedback2);
    if (policy_.feedback && now >= nextFeedback_) {
        Feedback fb;
        if (state_.feedback(src_, fb)) {
            // Bluetooth: fewer, bundled replies keep RFCOMM's queue empty (many small frames are what adds lag there).
            // Wi-Fi: every reply takes air time away from the next input packet, so also fewer.
            nextFeedback_ = now + std::chrono::milliseconds(!fb2 ? 40 : src_ == Source::Bluetooth ? 30 : src_ == Source::WiFi ? 25 : 10);
            if (fb2) {
                // Native rumble + telemetry effects, mixed on the PC (Force Feedback 2.0).
                TelemetryFrame t;
                bool haveT = hub_.telemetry && hub_.telemetry->latest(t, 500);
                uint8_t pattern = 0;
                int mixed = hub_.ffb ? hub_.ffb->mix(fb.largeMotor, fb.smallMotor, haveT ? &t : nullptr, pattern)
                                     : (fb.largeMotor > fb.smallMotor * 7 / 10 ? fb.largeMotor : fb.smallMotor * 7 / 10);
                v2::Writer w;
                w.u16(fb.echoSeq).u8(fb.largeMotor).u8(fb.smallMotor).u8(static_cast<uint8_t>(mixed)).u8(pattern).u16(160);
                out.push_back(v2::frame(v2::Feedback2, seq_++, w.bytes()));
                ++hub_.feedbackFrames;
            } else {
                const auto* b = reinterpret_cast<const uint8_t*>(&fb);
                out.emplace_back(b, b + sizeof fb);
                ++hub_.feedbackFrames;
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

    // Game telemetry for the phone dashboard, up to 30 Hz, only while a game adapter is delivering data.
    if ((caps_ & v2::CapTelemetry) && hub_.telemetry && now >= nextTelemetry_) {
        TelemetryFrame t;
        if (hub_.telemetry->latest(t, 1000)) {
            nextTelemetry_ = now + std::chrono::milliseconds(33);
            out.push_back(v2::frame(v2::Telemetry, seq_++, encodeTelemetryPayload(t,
                static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - start_).count()))));
        } else nextTelemetry_ = now + std::chrono::milliseconds(250);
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

    // Key names: right after a change, and again every 3 s because Wi-Fi may drop one.
    if (caps_ & v2::CapKeys) {
        uint32_t gen;
        std::vector<uint8_t> k = hub_.keys(gen);
        if (!k.empty() && k.size() <= v2::kMaxPayload && (gen != sentKeysGen_ || now >= nextKeys_)) {
            sentKeysGen_ = gen;
            nextKeys_ = now + std::chrono::seconds(3);
            out.push_back(v2::frame(v2::Keys, seq_++, k));
        }
    }

    // Screenshot: announce once captured, then a few chunks per input packet so steering is never starved.
    if (shotWanted_) {
        Hub::Shot sh = hub_.shot();
        if (sh.gen != shotAfterGen_) {
            shotWanted_ = false;
            v2::Writer w;
            size_t chunks = sh.ok && sh.data ? (sh.data->size() + v2::kShotChunk - 1) / v2::kShotChunk : 0;
            w.u8(shotId_).u8(sh.ok ? 1 : 0).u32(static_cast<uint32_t>(sh.ok && sh.data ? sh.data->size() : 0))
             .u16(static_cast<uint16_t>(chunks)).str(sh.name);
            out.push_back(v2::frame(v2::ShotInfo, seq_++, w.bytes()));
            if (chunks && chunks < 65000) {
                shotData_ = sh.data;
                for (size_t i = 0; i < chunks; ++i) shotQueue_.push_back(static_cast<uint16_t>(i));
            }
        } else if (now > shotDeadline_) shotWanted_ = false;
    }
    if (shotData_) {
        // The deadline is a stall timeout: it moves while chunks keep leaving, so a slow link (Bluetooth) can finish a
        // big image. A hard cap on the whole transfer stops anything that never completes.
        if (now > shotDeadline_ || now - shotStart_ > std::chrono::seconds(120)) { shotData_.reset(); shotQueue_.clear(); }
    }
    if (shotData_) {
        const int budget = shotQueue_.empty() ? 0 : shotPacer_.allow(std::chrono::duration<double>(now.time_since_epoch()).count());
        if (budget > 0) shotDeadline_ = std::max(shotDeadline_, now + std::chrono::seconds(10));
        for (int k = 0; k < budget && !shotQueue_.empty(); ++k) {
            uint16_t idx = shotQueue_.front();
            shotQueue_.pop_front();
            size_t off = size_t(idx) * v2::kShotChunk;
            size_t n = std::min(v2::kShotChunk, shotData_->size() - off);
            v2::Writer w;
            w.u8(shotId_).u16(idx);
            std::vector<uint8_t> payload = w.bytes();
            payload.insert(payload.end(), shotData_->begin() + off, shotData_->begin() + off + n);
            out.push_back(v2::frame(v2::ShotData, seq_++, payload));
        }
    }
}

std::vector<uint8_t> encodeTelemetryPayload(const TelemetryFrame& t, uint32_t timeMs) {
    v2::Writer w;
    w.u32(t.valid & 0xFFFF).u32(timeMs)
     .u8(t.gameId).u8(t.sessionState).f32(t.speedMps).f32(t.rpm).f32(t.maxRpm).u8(static_cast<uint8_t>(t.gear))
     .f32(t.fuelL).f32(t.fuelCapL).f32(t.engineTempC).f32(t.oilTempC);
    for (float v : t.tyreTempC) w.f32(v);
    w.u16(t.lap).u32(t.lapMs).u32(t.lastLapMs).u32(t.bestLapMs).u8(t.position).u8(t.flags)
     .f32(t.throttle).f32(t.brake).f32(t.steer);
    // Flight trailer (SPEC-v2.md 2.18): only when the adapter reports flight data, so car telemetry is byte for byte what it
    // was. Older phones read the fixed part and ignore trailing bytes.
    if (t.valid & TvFlightMask) {
        w.u32((t.valid & TvFlightMask) >> 19).f32(t.airspeedMps).f32(t.altitudeM).f32(t.vsiMps).f32(t.headingDeg)
         .f32(t.pitchDeg).f32(t.bankDeg).f32(t.gForce).f32(t.flaps).u8(t.gearDown);
    }
    return w.bytes();
}

} // namespace vs

#ifndef NOMINMAX
#define NOMINMAX   // winsock2.h pulls in windows.h: its min/max macros break std::numeric_limits
#endif
// Protocol v2 robustness tests: CRC, framing, stream splitting with noise, partial reads and corrupt frames.
// Build target protocol_test; exits non-zero on the first failure.
#include "InputState.h"
#include "Protocol.h"
#include <thread>
#include "net/ProtocolV2.h"
#include "net/Session.h"
#include "net/Cockpit.h"
#include <fstream>
#include "net/Sock.h"
#include <filesystem>
#include "telemetry/Impact.h"
#include "net/ChunkPacer.h"
#include "NetSim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <random>
#include <vector>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

static std::vector<uint8_t> input(uint16_t seq) {
    vs::Packet p = vs::neutralPacket();
    p.seq = seq;
    p.steer = static_cast<int16_t>(seq * 7);
    const auto* b = reinterpret_cast<const uint8_t*>(&p);
    return {b, b + sizeof p};
}

int main() {
    // CRC-16/CCITT-FALSE check value
    const char* nine = "123456789";
    CHECK(vs::v2::crc16(reinterpret_cast<const uint8_t*>(nine), 9) == 0x29B1);

    // frame -> parse round trip
    vs::v2::Writer w;
    w.u8(2).u8(1).u32(0x1F).str("2.0.0").str("PC");
    auto f = vs::v2::frame(vs::v2::Hello, 5, w.bytes());
    vs::v2::Message m; size_t used = 0;
    CHECK(vs::v2::parse(f.data(), f.size(), m, used) == vs::v2::Parse::Ok);
    CHECK(used == f.size() && m.type == vs::v2::Hello && m.seq == 5);
    CHECK(vs::v2::frame(vs::v2::Hello, 0, std::vector<uint8_t>(vs::v2::kMaxPayload)).size() ==
          vs::v2::kMaxPayload + vs::v2::kOverhead);
    CHECK(vs::v2::frame(vs::v2::Hello, 0, std::vector<uint8_t>(vs::v2::kMaxPayload + 1)).empty());
    // Shooter packet from a 1.3 phone: same 24 bytes, aim up/down in the old reserved slot.
    {
        uint8_t raw[24] = {0x56, 0x53, 1, 2, 9, 0, 0x10, 0x00, 0x20, 0x00, 0x30, 0x00, 0xFF, 0xFF, 0, 0, 0x01, 0, 0, 0, 0x00, 0xC0, 0, 0};
        vs::Packet sp;
        CHECK(vs::decode(raw, sizeof raw, sp));
        CHECK(sp.mode == 2 && sp.steer == 0x10 && sp.pitch == 0x20 && sp.rudder == 0x30 && sp.throttle == 0xFFFF);
        CHECK(sp.buttons == 1 && sp.aimY == -16384 && sp.presses == 0);
        // an older phone (car mode) leaves the slot zero: nothing changes for it
        raw[3] = 0; raw[20] = 0; raw[21] = 0;
        CHECK(vs::decode(raw, sizeof raw, sp) && sp.mode == 0 && sp.aimY == 0);
    }
    CHECK((vs::v2::kPcCaps & vs::v2::CapShooter) != 0);
    vs::v2::Reader r(m.payload, m.length);
    CHECK(r.u8() == 2 && r.u8() == 1 && r.u32() == 0x1F && r.str() == "2.0.0" && r.str() == "PC" && r.ok());

    // truncated frame needs more; corrupted frame is bad; oversize length is bad
    CHECK(vs::v2::parse(f.data(), f.size() - 1, m, used) == vs::v2::Parse::NeedMore);
    auto bad = f; bad[9] ^= 0x40;
    CHECK(vs::v2::parse(bad.data(), bad.size(), m, used) == vs::v2::Parse::Bad);
    uint8_t huge[10] = {0x56, 0x4D, 1, 0, 0xFF, 0xFF, 0, 0, 0, 0};
    CHECK(vs::v2::parse(huge, sizeof huge, m, used) == vs::v2::Parse::Bad);

    // reader never overruns
    uint8_t shortBuf[3] = {5, 'a', 'b'};
    vs::v2::Reader r2(shortBuf, 3);
    r2.str();
    CHECK(!r2.ok());

    // Stream: INPUT packets mixed with v2 frames, random noise and corrupt frames, delivered in random chunk sizes.
    std::mt19937 rng(1234);
    std::vector<uint8_t> stream;
    int expectPackets = 0, expectMsgs = 0;
    for (int i = 0; i < 2000; ++i) {
        int kind = rng() % 5;
        if (kind <= 1) { auto p = input(static_cast<uint16_t>(i)); stream.insert(stream.end(), p.begin(), p.end()); ++expectPackets; }
        else if (kind == 2) { stream.insert(stream.end(), f.begin(), f.end()); ++expectMsgs; }
        else if (kind == 3) { int n = rng() % 12; for (int k = 0; k < n; ++k) stream.push_back(static_cast<uint8_t>(rng() & 0x3F)); }   // noise without magic bytes
        else { stream.insert(stream.end(), bad.begin(), bad.end()); }   // corrupt v2 frame: must be skipped
    }
    vs::FrameSplitter split;
    int gotPackets = 0, gotMsgs = 0;
    size_t pos = 0;
    while (pos < stream.size()) {
        size_t n = std::min<size_t>(1 + rng() % 70, stream.size() - pos);
        split.feed(stream.data() + pos, n, [&](const vs::Packet&) { ++gotPackets; }, [&](const vs::v2::Message& mm) { if (mm.type == vs::v2::Hello) ++gotMsgs; });
        pos += n;
    }
    std::printf("stream: %d/%d input packets, %d/%d v2 messages\n", gotPackets, expectPackets, gotMsgs, expectMsgs);
    CHECK(gotPackets == expectPackets);
    CHECK(gotMsgs == expectMsgs);

    // Pure garbage never produces anything and never grows the buffer without bound.
    vs::FrameSplitter g;
    int junk = 0;
    for (int i = 0; i < 100000; ++i) { uint8_t b = static_cast<uint8_t>(rng()); g.feed(&b, 1, [&](const vs::Packet&) { ++junk; }, [&](const vs::v2::Message&) { ++junk; }); }
    std::printf("garbage: %d false frames\n", junk);
    CHECK(junk == 0);

    // Weak Wi-Fi: a tap whose packets were all lost is played back once; an older phone (presses = 0) is untouched.
    {
        auto count = [](bool newPhone) {
            vs::InputState st;
            vs::Packet p = vs::neutralPacket();
            int seen = 0; bool last = false;
            auto run = [&](int ms) {
                for (int t = 0; t < ms; t += 4) {
                    bool d = st.snapshot().packet.buttons & vs::BtnA;
                    if (d && !last) ++seen;
                    last = d;
                    std::this_thread::sleep_for(std::chrono::milliseconds(4));
                }
            };
            auto send = [&](bool down) { p.seq++; p.buttons = down ? vs::BtnA : 0; st.submit(p, vs::Source::WiFi, "test"); };
            auto press = [&] { if (newPhone) p.presses ^= vs::BtnA; };
            send(false); run(20);
            press(); send(true); run(40); send(false); run(60);          // received normally
            press(); p.seq += 10; send(false); run(200);                 // press and release both lost
            press(); send(true); run(40);                                // held...
            press(); p.seq += 10; send(true); run(120); send(false); run(60);   // ...release + press lost
            return seen;
        };
        int now = count(true), old = count(false);
        std::printf("lost taps: new phone %d/4, older phone %d/2\n", now, old);
        CHECK(now == 4);
        CHECK(old == 2);
    }

    // Session: stale and duplicated v2 messages are ignored, HELLO rebases, 16-bit wraparound works.
    {
        vs::Hub hub; vs::InputState st; vs::Session ses(hub, st, vs::Source::WiFi);
        auto hello = [&](uint16_t seq) {
            vs::v2::Writer h; h.u8(2).u8(0).u32(0x1F).str("2.0.0").str("phone");
            auto fr = vs::v2::frame(vs::v2::Hello, seq, h.bytes());
            vs::v2::Message hm; size_t u = 0; vs::v2::parse(fr.data(), fr.size(), hm, u); ses.onMessage(hm);
        };
        auto beat = [&](uint16_t seq, uint16_t rx) {
            vs::v2::Writer h; h.u32(1000).u16(rx).u16(0);
            auto fr = vs::v2::frame(vs::v2::Heartbeat, seq, h.bytes());
            vs::v2::Message hm; size_t u = 0; vs::v2::parse(fr.data(), fr.size(), hm, u); ses.onMessage(hm);
        };
        hello(65534);
        beat(65535, 10); CHECK(hub.phone().phoneRxRate == 10);
        beat(1, 20);     CHECK(hub.phone().phoneRxRate == 20);    // wrapped past 65535 and 0
        beat(1, 30);     CHECK(hub.phone().phoneRxRate == 20);    // duplicate
        beat(65535, 40); CHECK(hub.phone().phoneRxRate == 20);    // old message arriving late
        hello(0);                                                 // phone restarted: counter starts over
        beat(1, 50);     CHECK(hub.phone().phoneRxRate == 50);
        std::printf("session: stale/duplicate/wraparound handled\n");
    }

    // Pairing: known-answer tests for the crypto, then a full signed session.
    {
        using namespace vs;
        auto hexOf = [](const crypto::Digest& d) { std::string h; char b[3]; for (auto x : d) { std::snprintf(b, 3, "%02x", x); h += b; } return h; };
        CHECK(hexOf(crypto::sha256(reinterpret_cast<const uint8_t*>("abc"), 3)) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        CHECK(hexOf(crypto::sha256(nullptr, 0)) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        std::string two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";   // 2 blocks of padding
        CHECK(hexOf(crypto::sha256(reinterpret_cast<const uint8_t*>(two.data()), two.size())) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
        // RFC 4231 test cases 1 and 2 (and 6: key longer than the block size)
        std::vector<uint8_t> k1(20, 0x0b);
        CHECK(hexOf(crypto::hmacSha256(k1.data(), k1.size(), reinterpret_cast<const uint8_t*>("Hi There"), 8)) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
        CHECK(hexOf(crypto::hmacSha256(reinterpret_cast<const uint8_t*>("Jefe"), 4, reinterpret_cast<const uint8_t*>("what do ya want for nothing?"), 28)) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
        std::vector<uint8_t> k6(131, 0xaa);
        std::string m6 = "Test Using Larger Than Block-Size Key - Hash Key First";
        CHECK(hexOf(crypto::hmacSha256(k6.data(), k6.size(), reinterpret_cast<const uint8_t*>(m6.data()), m6.size())) == "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
        {   // Golden vector shared with the phone: computed with Java's javax.crypto, the provider Android uses (see SPEC-v2.md 2.10).
            uint8_t sec[16], pn[16], cn[16], pk[24];
            for (int i = 0; i < 16; ++i) { sec[i] = uint8_t(i + 1); pn[i] = uint8_t(0xA0 + i); cn[i] = uint8_t(0xB0 + i); }
            for (int i = 0; i < 24; ++i) pk[i] = uint8_t(i);
            auto key = sessionKey(sec, pn, cn);
            CHECK(hexOf(key) == "ce129a9fcb90a944aacea5878c46f0c468c613a7fa0505e20a492fc4ab3ffbb9");
            uint8_t mac[8]; inputMac(key, pk, 24, mac);
            crypto::Digest md{}; std::memcpy(md.data(), mac, 8);
            CHECK(hexOf(md).substr(0, 16) == "c4221bf7e3078464");
        }
        {   // PBKDF2-HMAC-SHA256: RFC 7914 / well-known vectors, and one computed with Java's PBKDF2WithHmacSHA256 (what the phone uses)
            uint8_t o[32]; auto h32 = [&](const uint8_t* b) { crypto::Digest d; std::memcpy(d.data(), b, 32); return hexOf(d); };
            crypto::pbkdf2Sha256(reinterpret_cast<const uint8_t*>("password"), 8, reinterpret_cast<const uint8_t*>("salt"), 4, 1, o);
            CHECK(h32(o) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
            crypto::pbkdf2Sha256(reinterpret_cast<const uint8_t*>("password"), 8, reinterpret_cast<const uint8_t*>("salt"), 4, 2, o);
            CHECK(h32(o) == "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
            crypto::pbkdf2Sha256(reinterpret_cast<const uint8_t*>("password"), 8, reinterpret_cast<const uint8_t*>("salt"), 4, 4096, o);
            CHECK(h32(o) == "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
            const uint8_t salt8[8] = {0, 1, 2, 3, 4, 5, 6, 7};
            crypto::pbkdf2Sha256(reinterpret_cast<const uint8_t*>("123456"), 6, salt8, 8, 1000, o);
            CHECK(h32(o) == "0408eb937562bade78cf9e5b0c3f51a05dec3b0c6e5e01ae3b7f0cd5a4db3520");
        }
        std::vector<uint8_t> raw{1, 2, 3, 4, 5, 250, 251, 252}, back;
        CHECK(crypto::base32Decode(crypto::base32Encode(raw.data(), raw.size()), back) && back == raw);
        CHECK(!crypto::base32Decode("AB!C", back));

        auto file = std::filesystem::temp_directory_path() / "vs_trust_test.txt";
        std::filesystem::remove(file);
        {
            TrustStore ts(file);
            CHECK(!ts.requirePairing() && ts.devices().empty());
            std::string code = ts.beginPairing();
            CHECK(code.size() == 6 && code.find_first_not_of("0123456789") == std::string::npos);   // six digits
            Hub hub; hub.trust = &ts; InputState st; Session ses(hub, st, Source::WiFi);
            uint8_t phoneNonce[kNonceLen]; crypto::randomBytes(phoneNonce, kNonceLen);
            std::vector<std::vector<uint8_t>> out;
            auto sendHello = [&](const uint8_t keyId[kKeyIdLen]) {
                v2::Writer h; h.u8(2).u8(0).u32(0x3FF).str("2.1.0").str("Test phone").u8(1);
                for (size_t i = 0; i < kKeyIdLen; ++i) h.u8(keyId[i]);
                for (auto b : phoneNonce) h.u8(b);
                auto fr = v2::frame(v2::Hello, 1, h.bytes()); v2::Message hm; size_t u = 0; v2::parse(fr.data(), fr.size(), hm, u);
                ses.onMessage(hm); out.clear(); ses.outgoing(out);
            };
            struct PcHello { bool known = false, pairing = false; uint8_t nonce[kNonceLen] = {}, salt[kPairSaltLen] = {}; };
            auto readPcHello = [&]() { PcHello r;
                for (auto& f : out) { v2::Message m; size_t used = 0; if (v2::parse(f.data(), f.size(), m, used) == v2::Parse::Ok && m.type == v2::Hello) {
                    v2::Reader rd(m.payload, m.length); rd.u8(); rd.u8(); rd.u32(); rd.str(); rd.str(); uint8_t fl = rd.u8(); r.known = fl & 1; r.pairing = fl & 4;
                    for (auto& b : r.nonce) b = rd.u8(); if (r.pairing) for (auto& b : r.salt) b = rd.u8(); CHECK(rd.ok()); } }
                return r; };
            // 1. a phone that only has the code knows no key id yet: the PC says "pairing is open" and hands out the public salt
            const uint8_t none[kKeyIdLen] = {0, 0, 0, 0};
            sendHello(none);
            PcHello first = readPcHello(); CHECK(!first.known && first.pairing);
            // 2. the phone derives the key from the code and the salt, then says HELLO again with that key id
            uint8_t id[kKeyIdLen], secret[kSecretLen];
            deriveFromCode(code, first.salt, id, secret);
            sendHello(id);
            PcHello second = readPcHello(); CHECK(second.known);
            uint8_t pcNonce[kNonceLen]; std::memcpy(pcNonce, second.nonce, kNonceLen);
            bool known = second.known; CHECK(known);
            auto key = sessionKey(secret, phoneNonce, pcNonce);
            std::deque<std::vector<uint8_t>> keep;   // stable addresses
            auto sign = [&](uint16_t seq, const crypto::Digest& k) {
                Packet p = neutralPacket(); p.seq = seq; p.steer = 1234;
                std::vector<uint8_t> pay(reinterpret_cast<uint8_t*>(&p), reinterpret_cast<uint8_t*>(&p) + kPacketSize);
                uint8_t mac[kMacLen]; inputMac(k, pay.data(), pay.size(), mac); pay.insert(pay.end(), mac, mac + kMacLen);
                keep.push_back(v2::frame(v2::SignedInput, seq, pay));   // Message::payload points into the frame: keep it alive
                auto& f = keep.back(); v2::Message m; size_t used = 0; v2::parse(f.data(), f.size(), m, used);
                return std::make_pair(f, m);
            };
            Packet got;
            auto good = sign(10, key);
            CHECK(ses.onSignedInput(good.second, got) && got.steer == 1234 && got.seq == 10);
            CHECK(ses.authenticated());
            CHECK(ts.devices().size() == 1 && ts.devices()[0].name == "Test phone");   // pending code became trusted
            CHECK(!ses.onSignedInput(good.second, got));                                  // replay of the same packet
            auto older = sign(9, key); CHECK(!ses.onSignedInput(older.second, got));       // older packet
            auto bad = sign(11, crypto::sha256(secret, 4)); CHECK(!ses.onSignedInput(bad.second, got));   // wrong key
            auto tampered = sign(12, key); auto copy = tampered.first; copy[8 + 5] ^= 1;   // flip a bit in the payload
            { v2::Message m; size_t used = 0; CHECK(v2::parse(copy.data(), copy.size(), m, used) != v2::Parse::Ok); }   // CRC catches it
            // a different session (new nonces) cannot reuse the old key
            ses.reset();
            CHECK(!ses.onSignedInput(sign(20, key).second, got));
            // persistence and revocation
            TrustStore again(file);
            CHECK(again.devices().size() == 1);
            uint8_t sec2[kSecretLen]; CHECK(again.lookup(id, sec2) && std::memcmp(sec2, secret, kSecretLen) == 0);
            again.setRequirePairing(true);
            TrustStore third(file); CHECK(third.requirePairing());
            third.remove(id); CHECK(third.devices().empty() && !third.lookup(id, sec2));
        }
        std::filesystem::remove(file);
        std::printf("pairing: crypto vectors, signed session, replay and wrong key rejected\n");
    }

    // Collision detection: hits show up the same at any telemetry rate; braking and cornering never count.
    {
        using vs::ImpactDetector;
        // Runs a scenario at a given sample rate and returns the largest impact reported.
        auto run = [](int hz, auto accel /* (t) -> pair<ax,az> in g */, double seconds) {
            ImpactDetector d; float peak = 0; const double dt = 1.0 / hz;
            for (double t = 0; t < seconds; t += dt) { auto a = accel(t); peak = std::max(peak, d.update(t, a.first, a.second)); }
            return peak;
        };
        auto brake = [](double t) { return std::make_pair(0.f, float(-std::min(1.5, t / 0.3 * 1.5))); };          // 0 to -1.5 g in 0.3 s
        auto corner = [](double t) { return std::make_pair(float(std::min(2.0, t / 0.4 * 2.0)), 0.f); };          // 0 to 2 g in 0.4 s
        auto crash = [](double t) { return std::make_pair(0.f, float(t < 1.0 ? 0.0 : t < 1.012 ? -4.0 * (t - 1.0) / 0.012 : -4.0)); };   // 4 g in 12 ms
        for (int hz : {30, 60, 120, 250}) {
            CHECK(run(hz, brake, 2.0) == 0.f);
            CHECK(run(hz, corner, 2.0) == 0.f);
            float c = run(hz, crash, 2.0);
            CHECK(c > 2.5f && c < 4.3f);
        }
        float c60 = run(60, crash, 2.0), c250 = run(250, crash, 2.0);
        CHECK(std::fabs(c60 - c250) < 1.2f);   // the old per-sample difference gave ~3x apart
        // Road noise (0.2 g jolts) is ignored.
        auto bumpy = [](double t) { return std::make_pair(0.f, float(std::fmod(t * 50, 1.0) < 0.5 ? 0.2 : -0.2)); };
        CHECK(run(120, bumpy, 2.0) == 0.f);
        // Duplicate datagram and a long pause do not make phantom hits.
        { ImpactDetector d; d.update(0, 0, 0); CHECK(d.update(0.0005, 5, 5) == 0.f); CHECK(d.update(5.0, 3, 3) == 0.f); }
        // Speed only (OutGauge): hard braking is no hit, hitting a wall at 30 m/s is.
        auto speedRun = [](int hz, auto speed) {
            ImpactDetector d; float peak = 0; const double dt = 1.0 / hz;
            for (double t = 0; t < 3.0; t += dt) peak = std::max(peak, d.updateSpeed(t, speed(t)));
            return peak;
        };
        for (int hz : {30, 60, 100}) {
            CHECK(speedRun(hz, [](double t) { return float(std::max(0.0, 40 - 20 * t)); }) == 0.f);   // 2 g braking from 40 m/s
            float w = speedRun(hz, [](double t) { return float(t < 1.0 ? 30.0 : t < 1.03 ? 30.0 * (1 - (t - 1.0) / 0.03) : 0.0); });   // 30 m/s to 0 in 30 ms
            CHECK(w > 2.5f);
        }
        std::printf("impact: rate independent, braking/cornering ignored\n");
    }

    // Link diagnostics: jitter separates a steady stream from an uneven one; heartbeats carry the round-trip spread.
    {
        auto jitterOf = [](bool uneven) {
            vs::InputState st; vs::Packet p = vs::neutralPacket();
            for (int i = 0; i < 80; ++i) {
                p.seq++; st.submit(p, vs::Source::WiFi, "t");
                // Spin instead of sleeping: Windows sleeps in ~15 ms steps, which would add jitter of its own to the "steady" case.
                const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(uneven ? (i % 2 ? 2 : 22) : 8);
                while (std::chrono::steady_clock::now() < until) {}
            }
            return st.diag();
        };
        auto steady = jitterOf(false), bumpy = jitterOf(true);
        CHECK(steady.jitterMs < 3.0 && bumpy.jitterMs > 6.0 && bumpy.jitterMs > steady.jitterMs * 2);
        CHECK(steady.packets == 80 && steady.meanGapMs > 5 && steady.meanGapMs < 20);
        CHECK(steady.lastPacketAgeMs >= 0 && steady.lastPacketAgeMs < 50 && steady.uptimeSec > 0.3);
        vs::InputState none; CHECK(none.diag().lastPacketAgeMs < 0 && none.diag().packets == 0);

        vs::Hub hub; vs::InputState st; vs::Session ses(hub, st, vs::Source::WiFi);
        auto msg = [&](vs::v2::Writer w, uint8_t type, uint16_t seq) { auto f = vs::v2::frame(type, seq, w.bytes()); vs::v2::Message m; size_t u = 0; vs::v2::parse(f.data(), f.size(), m, u); ses.onMessage(m); };
        { vs::v2::Writer h; h.u8(2).u8(0).u32(0x3FF).str("2.1.0").str("phone"); msg(h, vs::v2::Hello, 1); }
        { vs::v2::Writer w; w.u32(1000).u16(100).u16(5).u16(23).u16(18).u16(61).u16(140); msg(w, vs::v2::Heartbeat, 2); }
        auto ph = hub.phone();
        CHECK(ph.pingMs == 23 && ph.p50Ms == 18 && ph.p95Ms == 61 && ph.p99Ms == 140 && ph.heartbeatAgeMs >= 0);
        { vs::v2::Writer w; w.u32(2000).u16(100).u16(5).u16(25); msg(w, vs::v2::Heartbeat, 3); }   // an older phone: ping only
        ph = hub.phone(); CHECK(ph.pingMs == 25 && ph.p95Ms == -1);
        { vs::v2::Writer w; w.u32(3000).u16(100).u16(5).u16(0xFFFF).u16(0xFFFF).u16(0xFFFF).u16(0xFFFF); msg(w, vs::v2::Heartbeat, 4); }   // unknown
        ph = hub.phone(); CHECK(ph.pingMs == -1 && ph.p50Ms == -1 && ph.p99Ms == -1);
        std::printf("diagnostics: jitter %.1f vs %.1f ms, heartbeat percentiles ok\n", steady.jitterMs, bumpy.jitterMs);
    }

    // Shared vectors (protocol/vectors.txt): the Kotlin app is checked against the same file, so both must agree with the
    // independent Python generator. A missing or empty file is a failure, never a silent skip.
    {
        std::ifstream in(VS_VECTORS);
        CHECK(in.good());
        auto unhex = [](const std::string& h) { std::vector<uint8_t> v; if (h == "-") return v; for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back(uint8_t(std::stoi(h.substr(i, 2), nullptr, 16))); return v; };
        std::string line; int n = 0, crcN = 0, frameN = 0, parseN = 0, v1N = 0, badN = 0;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ls(line); std::string kind, name; ls >> kind >> name; ++n;
            if (kind == "crc") {
                std::string d, c; ls >> d >> c; auto v = unhex(d);
                CHECK(vs::v2::crc16(v.data(), v.size()) == std::stoi(c, nullptr, 16)); ++crcN;
            } else if (kind == "frame") {
                std::string t, f, s, p, fr; ls >> t >> f >> s >> p >> fr; auto payload = unhex(p), want = unhex(fr);
                auto got = vs::v2::frame(uint8_t(std::stoi(t, nullptr, 16)), uint16_t(std::stoi(s, nullptr, 16)), payload, uint8_t(std::stoi(f, nullptr, 16)));
                CHECK(got == want);
                vs::v2::Message m; size_t used = 0;
                CHECK(vs::v2::parse(want.data(), want.size(), m, used) == vs::v2::Parse::Ok && used == want.size());
                CHECK(m.type == std::stoi(t, nullptr, 16) && m.flags == std::stoi(f, nullptr, 16) && m.seq == std::stoi(s, nullptr, 16) && m.length == payload.size());
                CHECK(payload.empty() || std::memcmp(m.payload, payload.data(), payload.size()) == 0);
                ++frameN;
            } else if (kind == "parse") {
                std::string res, hx; size_t usedWant; ls >> res >> usedWant >> hx; auto v = unhex(hx);
                vs::v2::Message m; size_t used = 0;
                auto r = vs::v2::parse(v.data(), v.size(), m, used);
                CHECK((res == "OK" && r == vs::v2::Parse::Ok && used == usedWant) || (res == "NEED_MORE" && r == vs::v2::Parse::NeedMore) || (res == "BAD" && r == vs::v2::Parse::Bad));
                ++parseN;
            } else if (kind == "v1") {
                std::string hx; int mode, steer, pitch, rudder, thr, brk, aimY, presses; unsigned buttons, seq;
                ls >> hx >> mode >> steer >> pitch >> rudder >> thr >> brk >> buttons >> aimY >> seq >> presses; auto v = unhex(hx);
                vs::Packet p; CHECK(vs::decode(v.data(), v.size(), p));
                CHECK(p.mode == mode && p.steer == steer && p.pitch == pitch && p.rudder == rudder && p.throttle == thr && p.brake == brk);
                CHECK(p.buttons == buttons && p.aimY == aimY && p.seq == seq && p.presses == presses);
                ++v1N;
            } else if (kind == "v1bad") {
                std::string hx; ls >> hx; auto v = unhex(hx); vs::Packet p; CHECK(!vs::decode(v.data(), v.size(), p)); ++badN;
            } else if (kind != "enc") { std::printf("unknown vector kind %s\n", kind.c_str()); CHECK(false); }
        }
        CHECK(crcN >= 5 && frameN >= 7 && parseN >= 20 && v1N >= 5 && badN >= 3);   // the file must really contain them
        std::printf("shared vectors: %d crc, %d frame, %d parse, %d v1 decode, %d refused\n", crcN, frameN, parseN, v1N, badN);
    }

    // Network simulator: deterministic, and every effect does what it says.
    {
        using namespace vs::sim;
        auto run = [](NetProfile pr, int n) {
            NetSim sim(pr); std::vector<std::pair<double, int>> arrivals; std::vector<uint8_t> d(1, 0);
            for (int i = 0; i < n; ++i) { d[0] = uint8_t(i); for (auto& x : sim.offer(i * 8.3, d)) arrivals.push_back({x.atMs, i}); }
            std::sort(arrivals.begin(), arrivals.end());
            return std::make_pair(arrivals, sim);
        };
        NetProfile clean; auto c = run(clean, 1000);
        CHECK(c.first.size() == 1000 && c.second.lost() == 0);
        NetProfile lossy; lossy.loss = 0.1; auto l = run(lossy, 20000);
        double rate = double(l.second.lost()) / 20000; CHECK(rate > 0.09 && rate < 0.11);
        NetProfile burst; burst.burstEnter = 0.02; burst.burstExit = 0.25; burst.burstLoss = 0.95; auto b = run(burst, 20000);
        // losses come in runs: the longest run of consecutive losses is far longer than random 6% loss would give
        { std::vector<bool> got(20000, false); for (auto& a : b.first) got[a.second] = true; int run = 0, best = 0;
          for (bool g : got) { run = g ? 0 : run + 1; best = std::max(best, run); } CHECK(best >= 8); }
        NetProfile delay; delay.delayMs = 40; delay.jitterMs = 10; auto d = run(delay, 500);
        CHECK(d.first.front().first >= 40 && d.first.back().first <= 499 * 8.3 + 50.1);
        NetProfile reo; reo.reorder = 0.2; reo.jitterMs = 5; auto r = run(reo, 2000);
        int inversions = 0; for (size_t i = 1; i < r.first.size(); ++i) if (r.first[i].second < r.first[i - 1].second) ++inversions;
        CHECK(inversions > 100 && c.second.reordered() == 0);
        NetProfile dup; dup.duplicate = 0.1; auto u = run(dup, 10000);
        CHECK(u.first.size() > 10800 && u.first.size() < 11200 && u.second.duplicated() > 800);
        // same seed, same network; another seed, another
        NetProfile a1 = lossy; a1.jitterMs = 4; a1.reorder = 0.1; auto x1 = run(a1, 3000), x2 = run(a1, 3000); a1.seed = 2; auto x3 = run(a1, 3000);
        CHECK(x1.first == x2.first && x1.first != x3.first);
        std::printf("netsim: loss %.1f%%, bursts, jitter, %d inversions, duplicates, deterministic\n", rate * 100, inversions);
    }

    // The input path against a bad network: old and duplicated packets never move the state backwards, and taps survive
    // heavy bursty loss. Time is real (InputState reads the clock), so this scenario is kept short.
    {
        using namespace vs::sim;
        // (a) shuffled delivery of 600 packets: the final state is always the newest packet, never an old one
        NetProfile bad; bad.loss = 0.1; bad.jitterMs = 30; bad.reorder = 0.3; bad.duplicate = 0.1; bad.seed = 7;
        NetSim sim(bad); vs::InputState st; std::vector<Delivery> q;
        for (int i = 0; i < 600; ++i) {
            vs::Packet p = vs::neutralPacket(); p.seq = uint16_t(i + 1); p.steer = int16_t(i + 1);
            std::vector<uint8_t> raw(reinterpret_cast<uint8_t*>(&p), reinterpret_cast<uint8_t*>(&p) + sizeof p);
            for (auto& d : sim.offer(i * 8.3, raw)) q.push_back(std::move(d));
        }
        std::stable_sort(q.begin(), q.end(), [](const Delivery& a, const Delivery& b) { return a.atMs < b.atMs; });
        int lastSteer = 0; bool backwards = false;
        for (auto& d : q) {
            vs::Packet p; if (!vs::decode(d.data.data(), d.data.size(), p)) continue;
            st.submit(p, vs::Source::WiFi, "t");
            int now = st.snapshot().packet.steer; if (now < lastSteer) backwards = true; lastSteer = now;
        }
        CHECK(!backwards && lastSteer >= 580);   // ends on (about) the newest packet: the last few may have been lost

        // (b) 12 taps through a link that loses 25% and has long loss bursts. A phone with counters gets every tap through;
        //     the 1-bit parity of older phones recovers some, and that is printed for comparison.
        auto taps = [](bool counters) {
            NetProfile pr; pr.loss = 0.05; pr.burstEnter = 0.03; pr.burstExit = 0.2; pr.burstLoss = 0.95; pr.delayMs = 8; pr.jitterMs = 4; pr.seed = 11;
            NetSim sim(pr); vs::InputState st; std::vector<Delivery> q;
            uint16_t seq = 0; uint8_t count = 0; uint16_t parity = 0; bool down = false;
            const int total = 12 * 150 / 8;                      // 12 taps, 150 ms apart, packets every 8 ms
            for (int i = 0; i < total; ++i) {
                const double t = i * 8.0; const int phase = int(t) % 150;
                const bool want = phase >= 20 && phase < 70;      // a 50 ms tap
                if (want && !down) { ++count; parity ^= vs::BtnA; }
                down = want;
                vs::Packet p = vs::neutralPacket(); p.seq = ++seq; p.buttons = want ? vs::BtnA : 0; p.presses = parity;
                std::vector<uint8_t> raw(reinterpret_cast<uint8_t*>(&p), reinterpret_cast<uint8_t*>(&p) + sizeof p);
                for (auto& d : sim.offer(t, raw)) q.push_back(std::move(d));
                if (counters && (i % 3 == 0)) {   // the phone repeats its counters every ~25 ms
                    vs::v2::Writer w; w.u16(seq).u8(16); for (int k = 0; k < 16; ++k) w.u8(k == 0 ? count : 0);
                    auto fr = vs::v2::frame(vs::v2::PressCounts, seq, w.bytes());
                    for (auto& d : sim.offer(t, fr)) q.push_back(std::move(d));
                }
            }
            std::stable_sort(q.begin(), q.end(), [](const Delivery& a, const Delivery& b) { return a.atMs < b.atMs; });
            // deliver in real time at 1/4 speed of the virtual clock is too slow; deliver in virtual order with 2 ms real steps
            int seen = 0; bool last = false; size_t qi = 0; double vt = 0; const double endT = total * 8.0 + 400;
            vs::Hub hub; vs::Session ses(hub, st, vs::Source::WiFi);
            { vs::v2::Writer h; h.u8(2).u8(0).u32(0x3FF).str("2.1.0").str("sim"); auto f = vs::v2::frame(vs::v2::Hello, 1, h.bytes()); vs::v2::Message m; size_t u = 0; vs::v2::parse(f.data(), f.size(), m, u); ses.onMessage(m); }
            auto t0 = std::chrono::steady_clock::now();
            while (vt < endT) {
                vt = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();   // 1:1 real time
                while (qi < q.size() && q[qi].atMs <= vt) {
                    auto& d = q[qi++].data;
                    if (d.size() >= 2 && d[0] == 0x56 && d[1] == 0x4D) { vs::v2::Message m; size_t u = 0; if (vs::v2::parse(d.data(), d.size(), m, u) == vs::v2::Parse::Ok) ses.onMessage(m); }
                    else { vs::Packet p; if (vs::decode(d.data(), d.size(), p)) st.submit(p, vs::Source::WiFi, "t"); }
                }
                bool dn = st.snapshot().packet.buttons & vs::BtnA;
                if (dn && !last) ++seen;
                last = dn;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return seen;
        };
        int withCounters = taps(true), parityOnly = taps(false);
        std::printf("taps through a bursty-loss link: 12 sent, counters %d, parity only %d\n", withCounters, parityOnly);
        CHECK(withCounters >= 12);
        CHECK(parityOnly <= 13);
    }

    // Screenshot pacing: the long-run rate matches the transport, bursts stay small, an idle gap never builds a flood.
    {
        auto total = [](double rate, double hz, double secs, int* worstBurst) {
            vs::ChunkPacer p(rate); int sum = 0; *worstBurst = 0;
            for (double t = 0; t < secs; t += 1.0 / hz) { int n = p.allow(t); sum += n; *worstBurst = std::max(*worstBurst, n); }
            return sum;
        };
        int burst;
        int bt = total(vs::ChunkPacer::kBluetooth, 120, 4, &burst);   CHECK(bt >= 380 && bt <= 410 && burst <= 4);
        int wifi = total(vs::ChunkPacer::kWifi, 120, 4, &burst);      CHECK(wifi >= 1350 && wifi <= 1420 && burst <= 6);
        int usb = total(vs::ChunkPacer::kUsb, 120, 4, &burst);        CHECK(usb >= 5800 && usb <= 6100);
        vs::ChunkPacer p(vs::ChunkPacer::kBluetooth); p.allow(0); int idle = p.allow(30.0);   // 30 s of nothing
        CHECK(idle <= 4);
        std::printf("screenshot pacing: BT %d, Wi-Fi %d, USB %d chunks in 4 s\n", bt, wifi, usb);
    }

    // Force feedback: each situation picks one clear pattern, crash first.
    {
        // Fresh mixer per case; the first frame sets the gear it will compare against, then a gear shift's 110 ms click window passes.
        auto patternFor = [&](auto setup) {
            vs::ForceFeedback ffb;
            vs::TelemetryFrame t; t.sessionState = vs::SsDriving; t.valid = vs::TvRpm | vs::TvMaxRpm | vs::TvFlags | vs::TvSurface | vs::TvImpact | vs::TvGear;
            t.maxRpm = 8000; t.rpm = 1000; t.gear = 2;
            uint8_t pat = 99;
            ffb.mix(0, 0, &t, pat);
            std::this_thread::sleep_for(std::chrono::milliseconds(130));
            setup(t);
            ffb.mix(0, 0, &t, pat);
            return pat;
        };
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.rpm = 7800; }) == vs::kPatBuzz);
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.flags = vs::TfAbs; }) == vs::kPatPulses);
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.surfaceRumble = 0.8f; }) == vs::kPatRough);
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.flags = vs::TfOffTrack; t.speedMps = 20; }) == vs::kPatRough);
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.valid |= vs::TvSlip; t.slip = 1.3f; }) == vs::kPatSteady);   // slip effect is off by default
        { vs::ForceFeedback f2; auto c = f2.config(); c.fx[vs::FxSlip].enabled = true; f2.setConfig(c);
          vs::TelemetryFrame t; t.sessionState = vs::SsDriving; t.valid = vs::TvSlip | vs::TvGear; t.gear = 2; uint8_t pat = 99;
          f2.mix(0, 0, &t, pat); std::this_thread::sleep_for(std::chrono::milliseconds(130));
          t.slip = 0.6f; f2.mix(0, 0, &t, pat); CHECK(pat == vs::kPatSteady);                      // gripping
          t.slip = 1.3f; f2.mix(0, 0, &t, pat); CHECK(pat == vs::kPatSlip);                       // sliding
          t.valid = vs::TvGear; f2.mix(0, 0, &t, pat); CHECK(pat == vs::kPatSteady); }            // no slip data: nothing
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.gear = 3; }) == vs::kPatClick);
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.gear = 3; t.flags = vs::TfAbs; t.impactG = 4.f; }) == vs::kPatImpact);
        CHECK(patternFor([](vs::TelemetryFrame& t) { t.impactG = 0.2f; }) == vs::kPatSteady);   // small jolt: nothing
        std::printf("force feedback: pattern priority ok\n");
    }

    // A phone that restarts (its sequence starts over) is accepted at once; a merely late packet is still dropped.
    {
        vs::InputState st; vs::Packet p = vs::neutralPacket();
        p.seq = 5000; p.steer = 100; st.submit(p, vs::Source::WiFi, "t");
        p.seq = 4999; p.steer = -5; st.submit(p, vs::Source::WiFi, "t");           // late by one: dropped
        CHECK(st.snapshot().packet.steer == 100);
        p.seq = 4600; p.steer = -7; st.submit(p, vs::Source::WiFi, "t");           // late by 400: still just late
        CHECK(st.snapshot().packet.steer == 100);
        p.seq = 3; p.steer = 777; st.submit(p, vs::Source::WiFi, "t");             // restart
        CHECK(st.snapshot().packet.steer == 777);
        p.seq = 4; p.steer = 778; st.submit(p, vs::Source::WiFi, "t");
        CHECK(st.snapshot().packet.steer == 778);
        vs::InputState w; p.seq = 65530; p.steer = 5; w.submit(p, vs::Source::WiFi, "t"); p.seq = 2; p.steer = 6; w.submit(p, vs::Source::WiFi, "t");   // wraparound is forward, not a restart
        CHECK(w.snapshot().packet.steer == 6);
        std::printf("phone restart: accepted, late packets still dropped\n");
    }

    // Guessing the 6-digit code online: five wrong signed packets cancel the pending pairing; a short code is slow to stretch.
    {
        using namespace vs;
        auto file = std::filesystem::temp_directory_path() / "vs_trust_guess.txt"; std::filesystem::remove(file);
        TrustStore ts(file);
        auto t0 = std::chrono::steady_clock::now();
        std::string code = ts.beginPairing();
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        CHECK(code.size() == 6 && ts.pairingActive() && ms < 3000);
        uint8_t salt[kPairSaltLen]; CHECK(ts.pendingSalt(salt));
        Hub hub; hub.trust = &ts; InputState st; Session ses(hub, st, Source::WiFi);
        uint8_t nonce[kNonceLen] = {}; 
        v2::Writer h; h.u8(2).u8(0).u32(0x3FF).str("2.1.0").str("attacker").u8(1);
        for (size_t i = 0; i < kKeyIdLen; ++i) h.u8(salt[i]);     // the salt (and so the key id) is public
        for (auto b : nonce) h.u8(b);
        auto fr = v2::frame(v2::Hello, 1, h.bytes()); v2::Message hm; size_t u = 0; v2::parse(fr.data(), fr.size(), hm, u); ses.onMessage(hm);
        std::vector<std::vector<uint8_t>> out; ses.outgoing(out);
        // the attacker does not know the secret: it signs with a wrong guess
        std::deque<std::vector<uint8_t>> keep;
        for (int i = 0; i < kMaxPairFailures; ++i) {
            CHECK(ts.pairingActive() == (i < kMaxPairFailures));
            Packet p = neutralPacket(); p.seq = uint16_t(10 + i);
            std::vector<uint8_t> pay(reinterpret_cast<uint8_t*>(&p), reinterpret_cast<uint8_t*>(&p) + kPacketSize);
            crypto::Digest wrong = crypto::sha256(&salt[0], 1); uint8_t mac[kMacLen]; inputMac(wrong, pay.data(), pay.size(), mac); pay.insert(pay.end(), mac, mac + kMacLen);
            keep.push_back(v2::frame(v2::SignedInput, uint16_t(2 + i), pay)); v2::Message m; size_t used = 0; v2::parse(keep.back().data(), keep.back().size(), m, used);
            Packet got; CHECK(!ses.onSignedInput(m, got));
        }
        CHECK(!ts.pairingActive() && code.size() == 6);   // cancelled: the real phone must start a new pairing
        uint8_t s2[kPairSaltLen]; CHECK(!ts.pendingSalt(s2));
        std::filesystem::remove(file);
        std::printf("pairing code: 6 digits, stretched in %.0f ms, cancelled after %d wrong guesses\n", ms, kMaxPairFailures);
    }

    // A PC that requires pairing says only HELLO to a phone that has not proved itself.
    {
        using namespace vs;
        auto file = std::filesystem::temp_directory_path() / "vs_trust_strict.txt"; std::filesystem::remove(file);
        TrustStore ts(file); ts.setRequirePairing(true);
        Hub hub; hub.trust = &ts; TelemetryFrame tf; InputState st; Session ses(hub, st, Source::WiFi);
        v2::Writer h; h.u8(2).u8(0).u32(0x3FF).str("2.1.0").str("stranger");
        auto fr = v2::frame(v2::Hello, 1, h.bytes()); v2::Message hm; size_t u = 0; v2::parse(fr.data(), fr.size(), hm, u); ses.onMessage(hm);
        std::vector<std::vector<uint8_t>> out; ses.outgoing(out);
        int hello = 0, other = 0;
        for (auto& f : out) { v2::Message m; size_t used = 0; if (v2::parse(f.data(), f.size(), m, used) == v2::Parse::Ok) (m.type == v2::Hello ? hello : other)++; else other++; }
        CHECK(hello == 1 && other == 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        out.clear(); ses.outgoing(out); CHECK(out.empty());   // and nothing else follows (no heartbeat, keys or profile)
        std::filesystem::remove(file);
    }

    // Failsafe: buttons and gas go first, the wheel is held then eased to center, everything is neutral at the end.
    {
        using ms = std::chrono::milliseconds;
        auto shape = [](uint8_t mode, int age, ms window) {
            vs::Packet p = vs::neutralPacket();
            p.mode = mode; p.steer = 20000; p.pitch = -10000; p.rudder = 8000; p.throttle = 65535; p.brake = 65535; p.buttons = vs::BtnA;
            vs::InputState::failsafeShape(p, ms(age), window);
            return p;
        };
        auto car = shape(0, 100, ms(300));   CHECK(car.steer == 20000 && car.throttle == 65535 && car.buttons == vs::BtnA);
        car = shape(0, 270, ms(300));        CHECK(car.buttons == 0 && car.throttle == 0 && car.brake == 65535 && car.steer == 20000);
        car = shape(0, 375, ms(300));        CHECK(car.steer > 9000 && car.steer < 11000 && car.brake == 65535);   // halfway through the ramp
        car = shape(0, 460, ms(300));        CHECK(car.steer == 0 && car.brake == 0 && car.buttons == 0);
        auto wifi = shape(0, 500, ms(700));  CHECK(wifi.steer == 20000 && wifi.throttle == 0 && wifi.buttons == 0);   // held 500 ms on Wi-Fi
        auto plane = shape(1, 600, ms(700)); CHECK(plane.throttle == 65535 && plane.steer == 20000 && plane.buttons == 0);   // lever stays
        auto shot = shape(2, 260, ms(700));  CHECK(shot.steer < 20000 && shot.brake == 0 && shot.throttle == 0);   // move/aim ease out early
        auto zero = shape(2, 900, ms(700));  CHECK(zero.steer == 0 && zero.rudder == 0 && zero.throttle == 0);
        // end to end through snapshot(): gas is cut before the wheel lets go (USB window 300 ms)
        vs::InputState st; vs::Packet p = vs::neutralPacket();
        p.steer = 20000; p.throttle = 65535; p.brake = 65535; p.buttons = vs::BtnA; p.seq = 1;
        st.submit(p, vs::Source::Usb, "USB");
        std::this_thread::sleep_for(ms(100)); auto s1 = st.snapshot();
        std::this_thread::sleep_for(ms(200)); auto s2 = st.snapshot();
        std::this_thread::sleep_for(ms(400)); auto s3 = st.snapshot();
        CHECK(s1.live && s1.packet.throttle == 65535 && s1.packet.buttons == vs::BtnA);
        CHECK(s2.packet.throttle == 0 && s2.packet.steer > 0 && s2.packet.brake == 65535);
        CHECK(!s3.live && s3.packet.steer == 0 && s3.packet.brake == 0);
        std::printf("failsafe: per-input cut and ramp ok\n");
    }

    // PRESS_COUNTS: every tap is recovered exactly, however many were lost, and nothing is played twice.
    {
        struct Rig {
            vs::InputState st; vs::Packet p = vs::neutralPacket(); uint8_t c[16] = {}; int seen = 0; bool last = false;
            void run(int ms) {
                for (int t = 0; t < ms; t += 4) {
                    bool d = st.snapshot().packet.buttons & vs::BtnA;
                    if (d && !last) ++seen;
                    last = d;
                    std::this_thread::sleep_for(std::chrono::milliseconds(4));
                }
            }
            void send(bool down) { p.seq++; p.buttons = down ? vs::BtnA : 0; st.submit(p, vs::Source::WiFi, "t"); }
            void counts(int a, int seqOffset = 0) { c[0] = static_cast<uint8_t>(a); st.onPressCounts(vs::Source::WiFi, static_cast<uint16_t>(p.seq + seqOffset), c); }
        };
        auto scenario = [](int which) {
            Rig r;
            r.send(false); r.counts(0); r.run(20);                 // baseline
            if (which == 0) { r.send(true); r.counts(1); r.run(40); r.send(false); r.run(40); r.counts(1); }   // seen normally
            if (which == 1) { r.p.seq += 6; r.send(false); r.counts(2); r.run(400); }                           // two taps, every packet lost
            if (which == 2) { r.p.seq += 6; r.send(false); r.counts(1); r.counts(1); r.counts(1); r.run(250); }  // one lost tap, message repeated
            if (which == 3) { r.send(true); r.run(40); r.p.seq += 6; r.send(true); r.counts(2); r.run(300); }    // held; release+press lost
            if (which == 4) {                                                                                      // counter wraps 255 -> 1
                r.c[0] = 255; r.st.resetPressCounts(vs::Source::WiFi); r.send(false); r.counts(255); r.run(20);
                r.p.seq += 6; r.send(false); r.counts(1); r.run(400);
            }
            if (which == 5) { r.counts(1, 5); r.p.seq += 6; r.send(false); r.run(300); }   // message arrives ahead of its packet; that packet is lost
            return r.seen;
        };
        int a = scenario(0), b = scenario(1), c = scenario(2), d = scenario(3), e = scenario(4), f = scenario(5);
        std::printf("press counts: normal %d/1, 2 lost %d/2, repeated msg %d/1, held %d/2, wrap %d/2, early msg %d/1\n", a, b, c, d, e, f);
        CHECK(a == 1); CHECK(b == 2); CHECK(c == 1); CHECK(d == 2); CHECK(e == 2); CHECK(f == 1);
    }

    // ---- TELEMETRY payload: a driving frame is exactly the old 83 bytes; flight data adds an optional 37-byte trailer ----
    {
        vs::TelemetryFrame car; car.valid = vs::TvSpeed | vs::TvRpm | vs::TvGear | vs::TvInputs; car.speedMps = 40.f; car.rpm = 5000.f; car.gear = 3;
        auto a = vs::encodeTelemetryPayload(car, 1234);
        CHECK(a.size() == 83);
        vs::TelemetryFrame fl = car; fl.valid |= vs::TvAirspeed | vs::TvAltitude | vs::TvGearDown | vs::TvPitch; fl.airspeedMps = 61.f; fl.altitudeM = 1500.f; fl.pitchDeg = 3.f; fl.gearDown = 1;
        auto b = vs::encodeTelemetryPayload(fl, 1234);
        CHECK(b.size() == 83 + 37 && std::memcmp(a.data() + 8, b.data() + 8, 75) == 0);    // the fixed part is identical
        uint32_t lowValid; std::memcpy(&lowValid, b.data(), 4); CHECK(lowValid == (fl.valid & 0xFFFF));   // flight bits never leak into the old valid word
        uint32_t trailerBits; std::memcpy(&trailerBits, b.data() + 83, 4);
        CHECK(trailerBits == ((vs::TvAirspeed | vs::TvAltitude | vs::TvGearDown | vs::TvPitch) >> 19));
        float air; std::memcpy(&air, b.data() + 87, 4); CHECK(air == 61.f);
        CHECK(b.back() == 1);                                                             // gear down
        // the largest message stays far below the 1024-byte payload limit
        vs::TelemetryFrame all = fl; all.valid |= vs::TvFlightMask; CHECK(vs::encodeTelemetryPayload(all, 0).size() <= 200);
    }

    // ---- head tracking: the OpenTrack datagram, the session path, pairing rules ----
    {
#ifdef _WIN32
        WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
#endif
        uint8_t d[48]; vs::encodeOpenTrack(10.5, -20.25, 3.0, d);
        double v[6]; std::memcpy(v, d, 48);
        CHECK(v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 10.5 && v[4] == -20.25 && v[5] == 3.0);   // x y z (cm) then yaw pitch roll (degrees), little-endian doubles

        SOCKET rx = vs::openSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = 0; inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        CHECK(bind(rx, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
        vs::SockLen al = sizeof a; getsockname(rx, reinterpret_cast<sockaddr*>(&a), &al);
        const int port = ntohs(a.sin_port);
#ifdef _WIN32
        u_long nb = 1; ioctlsocket(rx, FIONBIO, &nb);
#else
        fcntl(rx, F_SETFL, fcntl(rx, F_GETFL, 0) | O_NONBLOCK);
#endif
        auto grab = [&](double out[6]) -> int {
            for (int i = 0; i < 100; ++i) { char b[64]; int n = recv(rx, b, sizeof b, 0); if (n > 0) { if (n == 48) std::memcpy(out, b, 48); return n; } std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
            return 0;
        };
        auto hello = [&](vs::Session& ses, uint32_t caps) { vs::v2::Writer h; h.u8(2).u8(0).u32(caps).str("2.1.0").str("sim"); auto f = vs::v2::frame(vs::v2::Hello, 1, h.bytes()); vs::v2::Message m; size_t u = 0; vs::v2::parse(f.data(), f.size(), m, u); ses.onMessage(m); };
        auto pose = [&](vs::Session& ses, uint16_t seq, uint8_t flags, float y, float p, float r) { vs::v2::Writer w; w.u8(flags).f32(y).f32(p).f32(r); auto f = vs::v2::frame(vs::v2::HeadPose, seq, w.bytes()); vs::v2::Message m; size_t u = 0; vs::v2::parse(f.data(), f.size(), m, u); ses.onMessage(m); };
        const uint32_t withHead = 0x7FF, withoutHead = 0x3FF;

        vs::Hub hub; vs::InputState st; vs::Session ses(hub, st, vs::Source::WiFi);
        hello(ses, withHead);
        pose(ses, 2, 1, 30.f, -10.f, 5.f);
        CHECK(hub.head.status().received == 1 && hub.head.status().sent == 0);          // off by default: counted, never forwarded
        double got[6] = {};
        CHECK(grab(got) == 0);
        hub.head.configure(true, port);
        pose(ses, 3, 1, 30.f, -10.f, 5.f);
        CHECK(grab(got) == 48 && got[3] == 30.0 && got[4] == -10.0 && got[5] == 5.0 && got[0] == 0.0);   // a real datagram, as OpenTrack reads it
        pose(ses, 4, 0, 1.f, 2.f, 3.f); CHECK(grab(got) == 0);                         // tracking lost: nothing sent
        pose(ses, 5, 1, std::nanf(""), 0.f, 0.f); pose(ses, 6, 1, 999.f, 0.f, 0.f);     // a NaN or an impossible angle is dropped
        CHECK(grab(got) == 0 && hub.head.status().received == 3 && hub.head.status().sent == 1);
        { vs::v2::Writer w; w.u8(1).f32(1.f); auto f = vs::v2::frame(vs::v2::HeadPose, 7, w.bytes()); vs::v2::Message m; size_t u = 0; vs::v2::parse(f.data(), f.size(), m, u); ses.onMessage(m); }   // truncated
        CHECK(grab(got) == 0 && hub.head.status().received == 3);
        // a phone that did not negotiate the capability is ignored
        vs::Session old(hub, st, vs::Source::WiFi); hello(old, withoutHead); pose(old, 2, 1, 1.f, 1.f, 1.f);
        CHECK(grab(got) == 0 && hub.head.status().received == 3);
        // with "require pairing" an unpaired phone cannot move the user's view
        {
            auto tf = std::filesystem::temp_directory_path() / "vs_head_trust_test.txt"; std::filesystem::remove(tf);
            vs::TrustStore ts(tf); ts.setRequirePairing(true);
            vs::Hub h2; h2.trust = &ts; h2.head.configure(true, port); vs::Session s2(h2, st, vs::Source::WiFi);
            hello(s2, withHead); pose(s2, 2, 1, 5.f, 5.f, 5.f);
            CHECK(grab(got) == 0 && h2.head.status().received == 0);
            std::filesystem::remove(tf);
        }
        // the saved setting survives a restart
        {
            auto cf = std::filesystem::temp_directory_path() / "vs_head_cfg_test.txt"; std::filesystem::remove(cf);
            vs::OpenTrackOut a1; a1.load(cf); CHECK(!a1.status().enabled && a1.status().port == 4242); a1.configure(true, 5555);
            vs::OpenTrackOut a2; a2.load(cf); CHECK(a2.status().enabled && a2.status().port == 5555);
            a2.configure(true, 99999); CHECK(a2.status().port == 4242);                  // a bad port falls back to the default
            std::filesystem::remove(cf);
        }
        closesocket(rx);
    }

    // ---- multi-device cockpit: roles, one main, panel buttons, per-device cleanup, kicks, pairing ----
    {
        using Clk = vs::CockpitRouter::Clock;
        auto t0 = Clk::now();
        auto hello = [](const char* name) { vs::v2::Writer h; h.u8(2).u8(0).u32(0x7FF).str("2.1.0").str(name); return vs::v2::frame(vs::v2::Hello, 1, h.bytes()); };
        auto input = [](uint16_t seq, int16_t steer, uint32_t buttons) { vs::Packet p = vs::neutralPacket(); p.seq = seq; p.steer = steer; p.buttons = buttons; std::vector<uint8_t> b(24); std::memcpy(b.data(), &p, 24); return b; };
        auto pose = [](uint16_t seq) { vs::v2::Writer w; w.u8(1).f32(10.f).f32(0.f).f32(0.f); return vs::v2::frame(vs::v2::HeadPose, seq, w.bytes()); };
        struct Rig {
            vs::Hub hub; vs::InputState st; vs::CockpitRouter r{hub, st, hub.devices};
            std::vector<vs::Reply> out;
            void send(const std::vector<uint8_t>& d, uint32_t ip, uint16_t port, vs::CockpitRouter::Clock::time_point now) { std::string t = "10.0.0." + std::to_string(ip); r.onDatagram(d.data(), d.size(), vs::PeerAddr{ip, port}, t, now, out); }
        };
        auto spin = [](int ms) { auto e = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); while (std::chrono::steady_clock::now() < e) {} };

        // registry: saved roles come back, hostile lines are ignored
        {
            auto f = std::filesystem::temp_directory_path() / "vs_devices_test.txt"; std::filesystem::remove(f);
            vs::DeviceRegistry a; a.load(f); CHECK(!a.enabled() && a.roleOf("x@1") == vs::DeviceRole::Unassigned);
            a.setEnabled(true); a.assign("Pad@10.0.0.2", vs::DeviceRole::Panel, 0x3); a.assign("key:ab12", vs::DeviceRole::Main);
            a.assign("bad=id", vs::DeviceRole::Main); a.assign("", vs::DeviceRole::Main);
            vs::DeviceRegistry b; b.load(f); uint32_t m = 0;
            CHECK(b.enabled() && b.roleOf("Pad@10.0.0.2", &m) == vs::DeviceRole::Panel && m == 0x3 && b.roleOf("key:ab12") == vs::DeviceRole::Main && b.roleOf("bad=id") == vs::DeviceRole::Unassigned);
            { std::ofstream o(f, std::ios::app); o << "role z=9 1\nrole q=1\nrole =2 3\ngarbage\nrole " << std::string(500, 'x') << "=1 1\n"; }
            vs::DeviceRegistry c; c.load(f); CHECK(c.roleOf("z") == vs::DeviceRole::Unassigned && c.roleOf("q") == vs::DeviceRole::Main && c.roleOf("Pad@10.0.0.2") == vs::DeviceRole::Panel);
            b.assign("Pad@10.0.0.2", vs::DeviceRole::Unassigned); CHECK(b.roleOf("Pad@10.0.0.2") == vs::DeviceRole::Unassigned);
            vs::DeviceRegistry d; d.load(f); CHECK(d.roleOf("Pad@10.0.0.2") == vs::DeviceRole::Unassigned);
            std::filesystem::remove(f);
        }
        // an unassigned device connects, is seen, and does nothing
        {
            Rig g; g.hub.devices.setEnabled(true);
            g.send(hello("PhoneM"), 1, 5000, t0); CHECK(!g.out.empty());                      // it still gets the HELLO answer (so it can pair)
            g.send(input(1, 20000, 0x1), 1, 5000, t0);
            auto sn = g.st.snapshot(); CHECK(!sn.live && sn.packet.steer == 0 && sn.packet.buttons == 0);
            g.r.tick(t0); auto dv = g.hub.devices.devices();
            CHECK(dv.size() == 1 && dv[0].role == vs::DeviceRole::Unassigned && dv[0].name == "PhoneM" && dv[0].id == "PhoneM@10.0.0.1" && !dv[0].controlling);
            g.r.shutdown();
        }
        // main + panel + dashboard + head, together
        {
            Rig g; auto& R = g.hub.devices; R.setEnabled(true);
            R.assign("Main@10.0.0.1", vs::DeviceRole::Main); R.assign("Pad@10.0.0.2", vs::DeviceRole::Panel, 0x6 /* B and X */);
            R.assign("Dash@10.0.0.3", vs::DeviceRole::Dashboard); R.assign("Head@10.0.0.4", vs::DeviceRole::Head);
            g.send(hello("Main"), 1, 1111, t0); g.send(hello("Pad"), 2, 2222, t0); g.send(hello("Dash"), 3, 3333, t0); g.send(hello("Head"), 4, 4444, t0);
            g.send(input(10, 9000, 0), 1, 1111, t0);
            auto s1 = g.st.snapshot(); CHECK(s1.live && s1.packet.steer == 9000 && s1.packet.buttons == 0);
            g.send(input(1, -30000, 0xFFFF), 2, 2222, t0);                    // the panel tries everything: only its two buttons count, never the wheel
            g.send(input(1, 30000, 0xFFFF), 3, 3333, t0); g.send(input(1, 30000, 0xFFFF), 4, 4444, t0);   // dashboard and head: ignored
            auto s2 = g.st.snapshot(); CHECK(s2.packet.steer == 9000 && s2.packet.buttons == 0x6);
            std::printf("cockpit: main steer %d, panel buttons 0x%X, dashboard and head input ignored\n", s2.packet.steer, s2.packet.buttons);
            // head pose: only the head-tracking device reaches OpenTrack's counter
            g.send(pose(2), 1, 1111, t0); g.send(pose(2), 3, 3333, t0); CHECK(g.hub.head.status().received == 0);
            g.send(pose(2), 4, 4444, t0); CHECK(g.hub.head.status().received == 1);
            g.r.tick(t0);
            auto dv = g.hub.devices.devices(); CHECK(dv.size() == 4);
            int controlling = 0; for (auto& d : dv) controlling += d.controlling; CHECK(controlling == 1);
            // the panel goes quiet: its buttons let go on their own after 250 ms, the wheel is untouched
            spin(320); g.send(input(11, 9500, 0), 1, 1111, Clk::now()); auto s3 = g.st.snapshot(); CHECK(s3.packet.buttons == 0 && s3.packet.steer == 9500);
            // a panel that sends again, then disconnects: released at once, the main device is not disturbed
            g.send(input(2, 0, 0x2), 2, 2222, Clk::now()); CHECK(g.st.snapshot().packet.buttons == 0x2);
            g.send(input(12, 9600, 0), 1, 1111, t0 + std::chrono::seconds(2));
            g.r.tick(t0 + std::chrono::seconds(4));                           // 4 s later: every peer except none sent anything after t0+2 s... the panel is gone
            auto s4 = g.st.snapshot(); CHECK(s4.packet.buttons == 0 && g.r.peers() <= 1);
            g.r.shutdown();
        }
        // two main devices never fight: the second waits, and takes over only when the first is gone
        {
            Rig g; auto& R = g.hub.devices; R.setEnabled(true);
            R.assign("A@10.0.0.1", vs::DeviceRole::Main); R.assign("B@10.0.0.2", vs::DeviceRole::Main);
            g.send(hello("A"), 1, 1, t0); g.send(hello("B"), 2, 2, t0);
            g.send(input(100, 1000, 0), 1, 1, t0); g.send(input(2000, -7000, 0), 2, 2, t0);
            CHECK(g.st.snapshot().packet.steer == 1000);                      // A holds the wheel; B's input is not mixed in
            g.send(input(101, 1100, 0), 1, 1, t0); g.send(input(2001, -7000, 0), 2, 2, t0); CHECK(g.st.snapshot().packet.steer == 1100);
            g.r.tick(t0); auto dv = g.hub.devices.devices(); bool bConflict = false, aDrives = false;
            for (auto& d : dv) { if (d.id == "B@10.0.0.2") bConflict = d.conflict; if (d.id == "A@10.0.0.1") aDrives = d.controlling; }
            CHECK(bConflict && aDrives);
            // A disappears (no packets for 4 s while B keeps talking)
            g.send(input(2002, -7000, 0), 2, 2, t0 + std::chrono::seconds(4)); g.r.tick(t0 + std::chrono::seconds(4));
            g.send(input(2003, -7100, 0), 2, 2, t0 + std::chrono::seconds(4)); CHECK(g.st.snapshot().packet.steer == -7100 && g.r.peers() == 1);
            g.r.shutdown();
        }
        // "Disconnect" drops a device now and ignores it for a while; a changed role takes effect and releases what the old role held
        {
            Rig g; auto& R = g.hub.devices; R.setEnabled(true); R.assign("Pad@10.0.0.2", vs::DeviceRole::Panel);
            g.send(hello("Pad"), 2, 2, t0); g.send(input(1, 0, 0x1), 2, 2, Clk::now()); CHECK(g.st.snapshot().packet.buttons == 0x1);
            R.assign("Pad@10.0.0.2", vs::DeviceRole::Dashboard); g.r.tick(Clk::now()); CHECK(g.st.snapshot().packet.buttons == 0);   // no longer a panel: its buttons are released
            R.assign("Pad@10.0.0.2", vs::DeviceRole::Panel); g.r.tick(Clk::now());
            R.kick("Pad@10.0.0.2"); g.r.tick(t0 + std::chrono::seconds(1)); CHECK(g.r.peers() == 0);
            g.send(hello("Pad"), 2, 2, t0 + std::chrono::seconds(2)); CHECK(g.r.peers() == 0);                     // still ignored
            g.send(hello("Pad"), 2, 2, t0 + std::chrono::seconds(12)); CHECK(g.r.peers() == 1);                    // free to come back
            g.r.shutdown();
        }
        // limits and pairing: at most 4 devices; with "require pairing" unsigned input is refused
        {
            Rig g; g.hub.devices.setEnabled(true);
            for (uint32_t i = 1; i <= 6; ++i) g.send(hello("P"), i, uint16_t(i), t0);
            CHECK(g.r.peers() == 4);
            auto tf = std::filesystem::temp_directory_path() / "vs_cockpit_trust_test.txt"; std::filesystem::remove(tf);
            vs::TrustStore ts(tf); ts.setRequirePairing(true); g.hub.trust = &ts;
            g.hub.devices.assign("P@10.0.0.1", vs::DeviceRole::Main); g.r.tick(t0);
            g.send(input(5, 12000, 0), 1, 1, t0); CHECK(!g.st.snapshot().live);
            g.hub.trust = nullptr; std::filesystem::remove(tf);
            g.r.shutdown();
        }
    }

#ifdef _WIN32
    // ---- the real Windows SimConnect loader: with no simulator it must wait politely, never crash, and say why ----
    {
        vs::TelemetryManager m; m.start(); m.select(6, "simconnect", 0, "Microsoft Flight Simulator");
        std::string state; for (int i = 0; i < 60 && state.find("Waiting for Microsoft Flight Simulator") != 0; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); state = m.info().state; }
        CHECK(state.find("Waiting for Microsoft Flight Simulator") == 0);
        CHECK(state.find("SimConnect.dll not found") != std::string::npos || state.find("not running") != std::string::npos);
        vs::TelemetryFrame t; CHECK(!m.latest(t, 1000) && !m.info().receiving);
        m.stop();
    }
#endif

    std::printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}

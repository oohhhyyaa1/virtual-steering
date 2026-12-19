#pragma once
// Protocol v2 message envelope. See SPEC-v2.md. INPUT stays the v1 24-byte packet; everything else is framed:
//   magic 'V''M' | type u8 | flags u8 | length u16 | msgSeq u16 | payload | crc16 (CCITT-FALSE over all before it)
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace vs::v2 {

constexpr uint16_t kMagic = 0x4D56;   // bytes 'V','M'
constexpr int kHeader = 8;
constexpr int kOverhead = 10;         // header + crc
constexpr int kMaxPayload = 1024;
constexpr uint8_t kProtoVersion = 2;

enum Type : uint8_t {
    Hello = 0x01, Feedback2 = 0x02, Telemetry = 0x03, Profile = 0x04,
    ProfileAck = 0x05, Settings = 0x06, Heartbeat = 0x07,
    // Screenshot of the PC screen, saved on both sides: phone asks (ShotRequest), PC answers ShotInfo then
    // ShotData chunks; the phone lists missing chunks in ShotNeed (count 0 = complete).
    ShotRequest = 0x08, ShotInfo = 0x09, ShotData = 0x0A, ShotNeed = 0x0B,
    SignedInput = 0x0E,   // phone -> PC (Wi-Fi, paired phones): the 24-byte input packet + 8-byte MAC
    HeadPose = 0x0F,      // phone -> PC: head tracking orientation (yaw, pitch, roll in degrees), forwarded to OpenTrack
    PressCounts = 0x0D,   // phone -> PC: cumulative press count per button, so lost taps are recovered exactly
    Keys = 0x0C,   // PC output mode and key names, for the key signs on the phone
};

enum Cap : uint32_t {
    CapFeedback2 = 1u << 0, CapTelemetry = 1u << 1, CapProfile = 1u << 2,
    CapSettings = 1u << 3, CapHeartbeat = 1u << 4, CapScreenshot = 1u << 5, CapShooter = 1u << 6,
    CapKeys = 1u << 7, CapPressCounts = 1u << 8, CapAuth = 1u << 9, CapHeadTracking = 1u << 10,
};
// What this PC build implements.
constexpr uint32_t kPcCaps = CapFeedback2 | CapTelemetry | CapProfile | CapHeartbeat | CapScreenshot | CapShooter | CapKeys | CapPressCounts | CapAuth | CapHeadTracking;
constexpr size_t kShotChunk = 1000;

inline uint16_t crc16(const uint8_t* d, size_t n) {
    uint16_t c = 0xFFFF;
    for (size_t i = 0; i < n; ++i) {
        c ^= static_cast<uint16_t>(d[i]) << 8;
        for (int b = 0; b < 8; ++b) c = (c & 0x8000) ? static_cast<uint16_t>((c << 1) ^ 0x1021) : static_cast<uint16_t>(c << 1);
    }
    return c;
}

// Little-endian payload builder.
class Writer {
public:
    Writer& u8(uint8_t v) { b_.push_back(v); return *this; }
    Writer& u16(uint16_t v) { u8(v & 0xFF); return u8(v >> 8); }
    Writer& u32(uint32_t v) { u16(v & 0xFFFF); return u16(v >> 16); }
    Writer& f32(float v) { uint32_t u; std::memcpy(&u, &v, 4); return u32(u); }
    Writer& str(const std::string& s) {
        size_t n = s.size() > 255 ? 255 : s.size();
        u8(static_cast<uint8_t>(n));
        b_.insert(b_.end(), s.begin(), s.begin() + n);
        return *this;
    }
    const std::vector<uint8_t>& bytes() const { return b_; }
private:
    std::vector<uint8_t> b_;
};

// Bounds-checked reader; ok() turns false on any overrun.
class Reader {
public:
    Reader(const uint8_t* d, size_t n) : d_(d), n_(n) {}
    uint8_t u8() { if (i_ + 1 > n_) { bad_ = true; return 0; } return d_[i_++]; }
    uint16_t u16() { uint16_t lo = u8(); return static_cast<uint16_t>(lo | (u8() << 8)); }
    uint32_t u32() { uint32_t lo = u16(); return lo | (static_cast<uint32_t>(u16()) << 16); }
    float f32() { uint32_t b = u32(); float f; static_assert(sizeof f == 4, "float is 32 bits"); std::memcpy(&f, &b, 4); return f; }
    std::string str() {
        size_t len = u8();
        if (i_ + len > n_) { bad_ = true; return {}; }
        std::string s(reinterpret_cast<const char*>(d_ + i_), len);
        i_ += len;
        return s;
    }
    bool ok() const { return !bad_; }
private:
    const uint8_t* d_; size_t n_; size_t i_ = 0; bool bad_ = false;
};

inline std::vector<uint8_t> frame(uint8_t type, uint16_t seq, const std::vector<uint8_t>& payload, uint8_t flags = 0) {
    // Keep the encoder's contract aligned with parse(): an oversized frame must
    // never be emitted because every conforming receiver will reject it.
    if (payload.size() > kMaxPayload) return {};
    std::vector<uint8_t> f;
    f.reserve(payload.size() + kOverhead);
    uint16_t len = static_cast<uint16_t>(payload.size());
    f.insert(f.end(), {0x56, 0x4D, type, flags, static_cast<uint8_t>(len & 0xFF), static_cast<uint8_t>(len >> 8),
                       static_cast<uint8_t>(seq & 0xFF), static_cast<uint8_t>(seq >> 8)});
    f.insert(f.end(), payload.begin(), payload.end());
    uint16_t c = crc16(f.data(), f.size());
    f.push_back(static_cast<uint8_t>(c & 0xFF));
    f.push_back(static_cast<uint8_t>(c >> 8));
    return f;
}

struct Message {
    uint8_t type = 0;
    uint8_t flags = 0;
    uint16_t seq = 0;
    const uint8_t* payload = nullptr;
    uint16_t length = 0;
};

// Result of looking at a buffer that starts with 'V''M'.
enum class Parse { Ok, NeedMore, Bad };

inline Parse parse(const uint8_t* d, size_t n, Message& m, size_t& used) {
    if (n < kHeader) return Parse::NeedMore;
    if (d[0] != 0x56 || d[1] != 0x4D) return Parse::Bad;
    uint16_t len = static_cast<uint16_t>(d[4] | (d[5] << 8));
    if (len > kMaxPayload) return Parse::Bad;
    if (n < static_cast<size_t>(len) + kOverhead) return Parse::NeedMore;
    uint16_t c = static_cast<uint16_t>(d[kHeader + len] | (d[kHeader + len + 1] << 8));
    if (crc16(d, kHeader + len) != c) return Parse::Bad;
    m.type = d[2];
    m.flags = d[3];
    m.seq = static_cast<uint16_t>(d[6] | (d[7] << 8));
    m.payload = d + kHeader;
    m.length = len;
    used = len + kOverhead;
    return Parse::Ok;
}

} // namespace vs::v2

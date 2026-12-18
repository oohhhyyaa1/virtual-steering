#pragma once
// Wire format shared with the Android app. See PROTOCOL.md.
#include <cstdint>
#include <cstring>

namespace vs {

constexpr uint16_t kMagic = 0x5356;   // bytes 'V','S' little-endian
constexpr uint8_t kVersion = 1;
constexpr int kPacketSize = 24;
constexpr uint16_t kDataPort = 28777;
constexpr uint16_t kDiscoveryPort = 28778;

enum class Mode : uint8_t { Car = 0, Plane = 1, Shooter = 2 };

#pragma pack(push, 1)
struct Packet {
    uint16_t magic;
    uint8_t version;
    uint8_t mode;
    uint16_t seq;
    int16_t steer;     // car steering / plane roll
    int16_t pitch;
    int16_t rudder;
    uint16_t throttle;
    uint16_t brake;
    uint32_t buttons;
    int16_t aimY;      // shooter: aim up/down (right stick Y). Older phones send 0 here (was reserved).
    uint16_t presses;  // one bit per button (14 LT, 15 RT in shooter mode), flipped by every press. Older phones: 0.
};
#pragma pack(pop)
static_assert(sizeof(Packet) == kPacketSize, "packet must be 24 bytes");

// PC -> phone, ~25 times a second on the same link: game rumble + the last seq received (lets the phone measure lag).
constexpr uint16_t kFeedbackMagic = 0x4656;  // bytes 'V','F'
constexpr int kFeedbackSize = 8;
#pragma pack(push, 1)
struct Feedback {
    uint16_t magic = kFeedbackMagic;
    uint8_t largeMotor = 0;   // 0..255, low-frequency rumble (crashes, engine)
    uint8_t smallMotor = 0;   // 0..255, high-frequency rumble (road texture)
    uint16_t echoSeq = 0;     // seq of the newest packet the PC got
    uint16_t reserved = 0;
};
#pragma pack(pop)
static_assert(sizeof(Feedback) == kFeedbackSize, "feedback must be 8 bytes");

// Button bits (match Xbox 360 layout).
enum Button : uint32_t {
    BtnA = 1u << 0, BtnB = 1u << 1, BtnX = 1u << 2, BtnY = 1u << 3,
    BtnLB = 1u << 4, BtnRB = 1u << 5, BtnBack = 1u << 6, BtnStart = 1u << 7,
    BtnDUp = 1u << 8, BtnDDown = 1u << 9, BtnDLeft = 1u << 10, BtnDRight = 1u << 11,
    BtnLThumb = 1u << 12, BtnRThumb = 1u << 13,
};

// x86/ARM are little-endian, so a memcpy is the decode.
inline bool decode(const uint8_t* data, size_t len, Packet& out) {
    if (len < kPacketSize) return false;
    std::memcpy(&out, data, kPacketSize);
    return out.magic == kMagic && out.version == kVersion;
}

inline Packet neutralPacket() {
    Packet p{};
    p.magic = kMagic;
    p.version = kVersion;
    return p;
}

} // namespace vs

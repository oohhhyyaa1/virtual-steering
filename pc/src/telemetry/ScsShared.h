#pragma once
// Shared-memory block written by the VirtualSteeringScs plugin inside Euro Truck Simulator 2 / American Truck
// Simulator and read by the PC app's "scs" telemetry adapter. Plain C layout, versioned; both sides compile it.
#include <cstdint>

namespace vs::scs {

constexpr wchar_t kMapName[] = L"Local\\VirtualSteeringScs";
constexpr uint32_t kMagic = 0x43535356;   // "VSSC"
constexpr uint32_t kVersion = 1;

#pragma pack(push, 4)
struct Shared {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t seq;     // odd while the plugin is writing, even when the block is consistent
    uint32_t running;          // 1 = driving, 0 = paused / menu
    uint32_t game;             // 1 = ETS2, 2 = ATS
    float speedMps;            // signed: negative when reversing
    float rpm, rpmLimit;
    int32_t gear;              // displayed gear: <0 reverse, 0 neutral
    float fuelL, fuelCapL;
    float waterTempC, oilTempC;
    float throttle, brake, steer;   // effective inputs; steer -1..1
    float accel[3];            // local linear acceleration, m/s^2
    uint32_t parkingBrake;
};
#pragma pack(pop)

} // namespace vs::scs

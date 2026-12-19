#pragma once
// Multi-device cockpit (SPEC-v2.md 2.21): several phones at once over Wi-Fi, each with ONE explicit role.
//
//   Main       steering, pedals, sticks and buttons (exactly the single-phone behaviour); gets the rumble. Only one device is Main at a time:
//              a second device given the same role waits ("conflict") until the first goes away, so two devices never fight over an axis.
//   Panel      only the buttons ticked for it, added to the main device's buttons (a spare phone as extra buttons).
//   Dashboard  shows telemetry; whatever it sends as input is ignored.
//   Head       sends head pose to OpenTrack only; input ignored.
//   Unassigned a device nobody has given a role yet: it can connect and be seen, and does nothing.
//
// Off by default: with it off the app behaves as before (the last phone to talk takes over). A device's role is remembered by its identity: the
// pairing key when it is paired, else its name and address. When a device goes quiet its panel buttons are released at once and its slot is
// freed; other devices are not touched.
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>


namespace vs {

enum class DeviceRole : uint8_t { Unassigned = 0, Main = 1, Panel = 2, Dashboard = 3, Head = 4 };
const char* roleName(DeviceRole r);

constexpr uint32_t kAllPanelButtons = 0x3FFF;   // the 14 standard controller buttons (not the triggers)

struct DeviceView {
    std::string id, name, ip;
    DeviceRole role = DeviceRole::Unassigned;
    uint32_t panelMask = kAllPanelButtons;
    bool authenticated = false;
    bool controlling = false;     // Main and currently the one driving
    bool conflict = false;        // Main, but another Main device is driving
    uint64_t packets = 0;
    double lastRxMs = 0;
};

class DeviceRegistry {
public:
    void load(const std::filesystem::path& file);      // "enabled=0|1" and "role <id>=<role> <mask>" lines
    bool enabled() const { std::lock_guard l(mu_); return enabled_; }
    void setEnabled(bool on);
    void assign(const std::string& id, DeviceRole r, uint32_t panelMask = kAllPanelButtons);
    void forget(const std::string& id);
    DeviceRole roleOf(const std::string& id, uint32_t* panelMask = nullptr) const;
    // For the Studio page.
    void publish(std::vector<DeviceView> v) { std::lock_guard l(mu_); live_ = std::move(v); }
    std::vector<DeviceView> devices() const { std::lock_guard l(mu_); return live_; }
    // "Disconnect": the device is dropped now and ignored for kKickSeconds, then free to come back.
    static constexpr int kKickSeconds = 10;
    void kick(const std::string& id) { std::lock_guard l(mu_); kicks_.insert(id); }
    std::set<std::string> takeKicks() { std::lock_guard l(mu_); auto k = std::move(kicks_); kicks_.clear(); return k; }

private:
    void saveLocked();
    mutable std::mutex mu_;
    std::filesystem::path file_;
    bool enabled_ = false;
    struct Entry { DeviceRole role; uint32_t mask; };
    std::map<std::string, Entry> roles_;
    std::vector<DeviceView> live_;
    std::set<std::string> kicks_;
};

} // namespace vs

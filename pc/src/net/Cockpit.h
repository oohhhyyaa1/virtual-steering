#pragma once
// The Wi-Fi router of the multi-device cockpit (roles and the registry: net/Devices.h; the idea: SPEC-v2.md 2.21).
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "net/Devices.h"
#include "net/Session.h"

namespace vs {

struct PeerAddr {
    uint32_t ip = 0; uint16_t port = 0;
    bool operator==(const PeerAddr& o) const { return ip == o.ip && port == o.port; }
};
struct Reply { PeerAddr to; std::vector<uint8_t> frame; };

// Everything the Wi-Fi server does with one datagram while the cockpit is on. No sockets: tested with synthetic datagrams.
class CockpitRouter {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int kMaxPeers = 4;
    static constexpr auto kIdle = std::chrono::seconds(3);   // a device this quiet is gone

    CockpitRouter(Hub& hub, InputState& state, DeviceRegistry& reg) : hub_(hub), state_(state), reg_(reg) {}
    void onDatagram(const uint8_t* d, size_t n, PeerAddr from, const std::string& ipText, Clock::time_point now, std::vector<Reply>& out);
    void tick(Clock::time_point now);     // call about 10 times a second: expiry, kicks, role changes, Studio list
    size_t peers() const { return peers_.size(); }
    void shutdown();                       // release everything (server stopping)

private:
    struct Peer {
        PeerAddr addr; std::string ip;
        std::unique_ptr<Session> session;
        std::string id, name;
        DeviceRole role = DeviceRole::Unassigned; uint32_t mask = kAllPanelButtons;
        int slot = 0;                       // panel slot in InputState
        bool isMain = false, conflict = false;
        uint64_t packets = 0;
        Clock::time_point lastRx{};
    };
    Peer* find(PeerAddr a);
    void refreshIdentity(Peer& p, bool force);
    void applyRole(Peer& p);
    void drop(size_t i);
    Hub& hub_; InputState& state_; DeviceRegistry& reg_;
    std::vector<std::unique_ptr<Peer>> peers_;
    std::map<std::string, Clock::time_point> blocked_;    // kicked devices
    std::map<uint32_t, Clock::time_point> blockedIp_;
    bool slotUsed_[InputState::kPanelSlots] = {};
    Peer* mainPeer_ = nullptr;
};

} // namespace vs

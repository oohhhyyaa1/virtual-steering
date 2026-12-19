#include "net/Cockpit.h"

namespace vs {

// ---------------------------------------------------------------- router
CockpitRouter::Peer* CockpitRouter::find(PeerAddr a) {
    for (auto& p : peers_) if (p->addr == a) return p.get();
    return nullptr;
}

static std::string ipOnly(const std::string& s) { return s; }

void CockpitRouter::refreshIdentity(Peer& p, bool force) {
    std::string id;
    const std::string key = p.session->keyIdHex();
    if (!key.empty()) id = "key:" + key;                                       // paired: stable across address changes
    else id = (p.session->deviceName().empty() ? std::string("device") : p.session->deviceName()) + "@" + ipOnly(p.ip);
    p.name = p.session->deviceName().empty() ? "Phone" : p.session->deviceName();
    if (force || id != p.id) { p.id = id; applyRole(p); }
}

void CockpitRouter::applyRole(Peer& p) {
    uint32_t mask = kAllPanelButtons;
    DeviceRole role = reg_.roleOf(p.id, &mask);
    const bool wasMain = p.isMain;
    if (role != p.role || mask != p.mask || p.role == DeviceRole::Unassigned) {
        // Leaving a role releases what that role held.
        if (p.role == DeviceRole::Panel && role != DeviceRole::Panel) state_.clearPanel(p.slot);
        if (wasMain && role != DeviceRole::Main) { if (mainPeer_ == &p) mainPeer_ = nullptr; p.isMain = false; }
        p.role = role; p.mask = mask;
    }
    Session::Policy pol{false, false, false, false, false};
    if (p.role == DeviceRole::Main) pol = Session::Policy{true, true, true, false, true};
    else if (p.role == DeviceRole::Head) pol.head = true;
    const bool wasReporting = p.session->policy().report;
    p.session->setPolicy(pol);
    if (pol.report && !wasReporting) p.session->announce();
}

void CockpitRouter::drop(size_t i) {
    Peer& p = *peers_[i];
    if (p.role == DeviceRole::Panel) state_.clearPanel(p.slot);
    slotUsed_[p.slot] = false;
    if (mainPeer_ == &p) mainPeer_ = nullptr;
    p.session->reset();
    peers_.erase(peers_.begin() + static_cast<long>(i));
}

void CockpitRouter::onDatagram(const uint8_t* d, size_t n, PeerAddr from, const std::string& ipText, Clock::time_point now, std::vector<Reply>& out) {
    if (auto it = blockedIp_.find(from.ip); it != blockedIp_.end()) { if (now < it->second) return; blockedIp_.erase(it); }
    Peer* p = find(from);
    if (!p) {
        if (peers_.size() >= static_cast<size_t>(kMaxPeers)) return;
        int slot = -1; for (int i = 0; i < InputState::kPanelSlots; ++i) if (!slotUsed_[i]) { slot = i; break; }
        if (slot < 0) return;
        auto np = std::make_unique<Peer>();
        np->addr = from; np->ip = ipText; np->slot = slot; slotUsed_[slot] = true;
        np->session = std::make_unique<Session>(hub_, state_, Source::WiFi);
        np->session->setPolicy(Session::Policy{false, false, false, false, false});     // nothing until a role says otherwise
        np->lastRx = now; p = np.get(); peers_.push_back(std::move(np));
        refreshIdentity(*p, true);
    }
    p->lastRx = now;
    const bool strict = hub_.trust && hub_.trust->requirePairing();      // Wi-Fi input must be signed by a paired phone
    Packet pk; bool haveInput = false;
    auto reply = [&] {
        std::vector<std::vector<uint8_t>> frames; p->session->outgoing(frames);
        for (auto& f : frames) out.push_back({from, std::move(f)});
    };
    if (n >= 2 && d[0] == 0x56 && d[1] == 0x4D) {
        v2::Message m; size_t used = 0;
        if (v2::parse(d, n, m, used) != v2::Parse::Ok || used != n) return;
        if (m.type == v2::SignedInput) {
            if (!p->session->onSignedInput(m, pk)) return;
            haveInput = true; refreshIdentity(*p, false);                  // a verified signature gives the paired identity
        } else {
            p->session->onMessage(m);
            refreshIdentity(*p, false);
            if (m.type == v2::Hello) { reply(); return; }                  // answer at once (a PC that requires pairing never accepts input from a new phone yet)
            return;
        }
    } else {
        if (strict) return;                                                // unsigned (older phone) input is refused when pairing is required
        if (!decode(d, static_cast<int>(n), pk)) return;
        haveInput = true;
    }
    if (!haveInput) return;
    ++p->packets;
    switch (p->role) {
    case DeviceRole::Main:
        if (mainPeer_ == nullptr || mainPeer_ == p) {
            mainPeer_ = p; p->isMain = true; p->conflict = false;
            state_.submit(pk, Source::WiFi, p->ip.c_str());
        } else p->conflict = true;                                         // another Main device is driving: this one waits, it does not fight
        break;
    case DeviceRole::Panel: state_.submitPanel(p->slot, pk.buttons & p->mask); break;
    default: break;                                                        // Dashboard, Head, Unassigned: input is ignored
    }
    reply();
}

void CockpitRouter::tick(Clock::time_point now) {
    for (const std::string& id : reg_.takeKicks()) {
        for (size_t i = 0; i < peers_.size(); ++i) if (peers_[i]->id == id) {
            blockedIp_[peers_[i]->addr.ip] = now + std::chrono::seconds(DeviceRegistry::kKickSeconds);
            drop(i); break;
        }
    }
    for (size_t i = 0; i < peers_.size();) {
        if (now - peers_[i]->lastRx > kIdle) drop(i); else ++i;            // a quiet device frees its slot; panel buttons were already let go by the 250 ms rule
    }
    for (auto& p : peers_) applyRole(*p);                                  // roles may have been changed in Studio
    if (mainPeer_) { bool still = false; for (auto& p : peers_) if (p.get() == mainPeer_ && p->role == DeviceRole::Main) still = true; if (!still) mainPeer_ = nullptr; }
    std::vector<DeviceView> v;
    for (auto& p : peers_) {
        DeviceView d; d.id = p->id; d.name = p->name; d.ip = p->ip; d.role = p->role; d.panelMask = p->mask; d.authenticated = p->session->authenticated();
        d.controlling = mainPeer_ == p.get(); d.conflict = p->role == DeviceRole::Main && mainPeer_ != nullptr && mainPeer_ != p.get();
        d.packets = p->packets; d.lastRxMs = std::chrono::duration<double, std::milli>(now - p->lastRx).count();
        v.push_back(std::move(d));
    }
    reg_.publish(std::move(v));
}

void CockpitRouter::shutdown() {
    while (!peers_.empty()) drop(peers_.size() - 1);
    reg_.publish({});
}

} // namespace vs

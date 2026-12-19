#include "net/Servers.h"
#include "net/Session.h"

#include "net/Sock.h"
#include "net/Cockpit.h"

namespace vs {

void UdpServer::run() {
    SOCKET s = openSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kDataPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        setStatus("Port 28777 busy (is another copy running?)", false);
        if (s != INVALID_SOCKET) closesocket(s);
        return;
    }
    // Ask the network to put replies ahead of downloads (Windows ignores this unless a policy allows it).
    int tos = 0xB8;
    setsockopt(s, IPPROTO_IP, IP_TOS, reinterpret_cast<const char*>(&tos), sizeof tos);
    setStatus("Listening on UDP 28777", true);

    uint8_t buf[2048];
    sockaddr_in peer{};       // last phone that sent us a packet: replies go back there
    Session session(*hub_, *state_, Source::WiFi);
    std::vector<std::vector<uint8_t>> out;
    // Multi-device cockpit (off by default): when on, every datagram goes to the router instead of the single-phone logic below.
    CockpitRouter router(*hub_, *state_, hub_->devices);
    bool cockpitOn = false;
    auto lastTick = CockpitRouter::Clock::now();
    auto sendTo = [&](const Reply& r) {
        sockaddr_in to{}; to.sin_family = AF_INET; to.sin_addr.s_addr = r.to.ip; to.sin_port = r.to.port;
        sendto(s, reinterpret_cast<const char*>(r.frame.data()), static_cast<int>(r.frame.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
    };
    while (running()) {
        const bool multi = hub_->devices.enabled();
        if (multi != cockpitOn) { if (!multi) { router.shutdown(); session.reset(); peer = sockaddr_in{}; } cockpitOn = multi; }
        if (cockpitOn) {
            auto now = CockpitRouter::Clock::now();
            if (now - lastTick >= std::chrono::milliseconds(100)) { router.tick(now); lastTick = now; }
        }
        if (waitReadable(s, 20) <= 0) continue;
        sockaddr_in from{};
        SockLen fromLen = sizeof from;
        int n = recvfrom(s, reinterpret_cast<char*>(buf), sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) continue;
        if (cockpitOn) {
            char ipt[INET_ADDRSTRLEN] = {}; inet_ntop(AF_INET, &from.sin_addr, ipt, sizeof ipt);
            std::vector<Reply> reps; router.onDatagram(buf, static_cast<size_t>(n), PeerAddr{from.sin_addr.s_addr, from.sin_port}, ipt, CockpitRouter::Clock::now(), reps);
            for (const Reply& r : reps) sendTo(r);
            continue;
        }
        bool samePeer = from.sin_addr.s_addr == peer.sin_addr.s_addr && from.sin_port == peer.sin_port;
        const bool strict = hub_->trust && hub_->trust->requirePairing();   // Wi-Fi input must be signed by a paired phone
        // While a paired phone is driving, a stranger cannot take its place (neither by HELLO nor by raw packets).
        const bool occupied = strict && !samePeer && session.authenticated() && state_->snapshot().live;
        Packet p;
        bool haveInput = false;
        if (n >= 2 && buf[0] == 0x56 && buf[1] == 0x4D) {   // v2 message: exactly one per datagram
            v2::Message m;
            size_t used = 0;
            if (v2::parse(buf, n, m, used) != v2::Parse::Ok || used != static_cast<size_t>(n)) continue;
            if (occupied) continue;
            if (m.type == v2::SignedInput) {
                if (!samePeer) continue;                 // the session (and its key) belongs to the peer that said HELLO
                if (!session.onSignedInput(m, p)) continue;
                haveInput = true;
            } else {
                if (!samePeer) { session.reset(); peer = from; }
                session.onMessage(m);
                if (m.type == v2::Hello) {
                    // Answer a HELLO at once. The reply used to wait for the next input packet, which a PC that requires pairing
                    // never accepts from a phone that is not paired yet: it could never learn the pairing salt.
                    out.clear();
                    session.outgoing(out);
                    for (auto& f : out)
                        sendto(s, reinterpret_cast<const char*>(f.data()), static_cast<int>(f.size()), 0, reinterpret_cast<sockaddr*>(&peer), sizeof peer);
                }
                continue;
            }
        } else {
            if (strict || occupied) continue;            // unsigned (older phone) input is refused when pairing is required
            if (!decode(buf, n, p)) continue;
            if (!samePeer) { session.reset(); peer = from; }
            haveInput = true;
        }
        if (!haveInput) continue;
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        state_->submit(p, Source::WiFi, ip);
        // Reply right after a packet arrives, so the echoed seq is fresh and the phone can time the round trip.
        out.clear();
        session.outgoing(out);
        for (auto& f : out)
            sendto(s, reinterpret_cast<const char*>(f.data()), static_cast<int>(f.size()), 0,
                   reinterpret_cast<sockaddr*>(&peer), sizeof peer);
    }
    router.shutdown();
    session.reset();
    closesocket(s);
}


} // namespace vs

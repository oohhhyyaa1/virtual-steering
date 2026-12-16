#include "net/Servers.h"
#include "net/Session.h"

#include <winsock2.h>
#include <ws2tcpip.h>

namespace vs {

void TcpServer::run() {
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kDataPort);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // adb reverse delivers to localhost only
    if (ls == INVALID_SOCKET || bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 ||
        listen(ls, 1) != 0) {
        setStatus("TCP port 28777 busy", false);
        if (ls != INVALID_SOCKET) closesocket(ls);
        return;
    }

    while (running()) {
        setStatus("Waiting for phone over USB", true);
        if (waitReadable(ls, 200) <= 0) continue;
        SOCKET c = accept(ls, nullptr, nullptr);
        if (c == INVALID_SOCKET) continue;
        setNonBlocking(c);
        BOOL noDelay = TRUE;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&noDelay), sizeof noDelay);
        setStatus("Phone connected over USB", true);

        FrameSplitter dec;
        Session session(*hub_, *state_, Source::Usb);
        std::vector<std::vector<uint8_t>> out;
        uint8_t buf[1024];
        bool dead = false;
        while (running() && !dead) {
            // A new connection waiting means the phone app restarted and this one is dead: switch to the new one.
            if (waitReadable(ls, 0) > 0) break;
            int r = waitReadable(c, 20);
            if (r < 0) break;
            if (r == 0) continue;
            int n = recv(c, reinterpret_cast<char*>(buf), sizeof buf, 0);
            if (n <= 0) break;  // phone closed the link
            bool gotPacket = false;
            dec.feed(buf, n,
                [&](const Packet& p) { state_->submit(p, Source::Usb, "USB"); gotPacket = true; },
                [&](const v2::Message& m) { session.onMessage(m); });
            if (!gotPacket) continue;
            // Reply right after a packet arrives, so the echoed seq is fresh and the phone can time the round trip.
            out.clear();
            session.outgoing(out);
            for (auto& f : out)
                if (!trySend(c, f.data(), static_cast<int>(f.size()))) { dead = true; break; }
        }
        session.reset();
        closesocket(c);
    }
    closesocket(ls);
}


} // namespace vs

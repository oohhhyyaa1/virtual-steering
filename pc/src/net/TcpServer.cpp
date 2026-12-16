#include "net/Servers.h"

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

        StreamDecoder dec;
        uint8_t buf[1024];
        FeedbackClock clock;
        while (running()) {
            // A new connection waiting means the phone app restarted and this one is dead: switch to the new one.
            if (waitReadable(ls, 0) > 0) break;
            int r = waitReadable(c, 20);
            if (r < 0) break;
            if (r == 0) continue;
            int n = recv(c, reinterpret_cast<char*>(buf), sizeof buf, 0);
            if (n <= 0) break;  // phone closed the link
            dec.feed(buf, n, [&](const Packet& p) { state_->submit(p, Source::Usb, "USB"); });
            // Reply right after a packet arrives, so the echoed seq is fresh and the phone can time the round trip.
            Feedback fb;
            if (clock.due() && state_->feedback(Source::Usb, fb) && !trySend(c, &fb, sizeof fb)) break;
        }
        closesocket(c);
    }
    closesocket(ls);
}


} // namespace vs

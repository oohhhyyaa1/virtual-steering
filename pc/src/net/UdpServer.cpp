#include "net/Servers.h"

#include <winsock2.h>
#include <ws2tcpip.h>

namespace vs {

void UdpServer::run() {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kDataPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        setStatus("Port 28777 busy (is another copy running?)", false);
        if (s != INVALID_SOCKET) closesocket(s);
        return;
    }
    setStatus("Listening on UDP 28777", true);

    uint8_t buf[512];
    sockaddr_in peer{};       // last phone that sent us a packet: feedback goes back there
    FeedbackClock clock;
    while (running()) {
        if (waitReadable(s, 20) <= 0) continue;
        sockaddr_in from{};
        int fromLen = sizeof from;
        int n = recvfrom(s, reinterpret_cast<char*>(buf), sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) continue;
        Packet p;
        if (!decode(buf, n, p)) continue;
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        state_->submit(p, Source::WiFi, ip);
        peer = from;
        // Reply right after a packet arrives, so the echoed seq is fresh and the phone can time the round trip.
        Feedback fb;
        if (clock.due() && state_->feedback(Source::WiFi, fb))
            sendto(s, reinterpret_cast<const char*>(&fb), sizeof fb, 0, reinterpret_cast<sockaddr*>(&peer), sizeof peer);
    }
    closesocket(s);
}


} // namespace vs

#include "net/Servers.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstring>

namespace vs {

void Discovery::run() {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL reuse = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&reuse), sizeof reuse);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kDiscoveryPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        setStatus("Discovery port 28778 busy", false);
        if (s != INVALID_SOCKET) closesocket(s);
        return;
    }
    setStatus("Phone can auto-find this PC", true);
    const std::string reply = "VS_HERE|" + hostName();

    char buf[64];
    while (running()) {
        if (waitReadable(s, 200) <= 0) continue;
        sockaddr_in from{};
        int fromLen = sizeof from;
        int n = recvfrom(s, buf, sizeof buf - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) continue;
        buf[n] = 0;
        if (std::strncmp(buf, "VS_DISCOVER", 11) != 0) continue;
        sendto(s, reply.data(), static_cast<int>(reply.size()), 0, reinterpret_cast<sockaddr*>(&from), fromLen);
    }
    closesocket(s);
}


} // namespace vs

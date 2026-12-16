// Test sender: pretends to be the phone and sends a sweeping steering signal over UDP.
// Usage: fake_phone [pc-ip] [seconds]   (default 127.0.0.1, 10 s)
#include "Protocol.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    const char* ip = argc > 1 ? argv[1] : "127.0.0.1";
    int seconds = argc > 2 ? std::atoi(argv[2]) : 10;
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(vs::kDataPort);
    inet_pton(AF_INET, ip, &to.sin_addr);

    std::printf("Sending to %s:%u for %d s...\n", ip, vs::kDataPort, seconds);
    vs::Packet p = vs::neutralPacket();
    const int rate = 120;
    for (int i = 0; i < seconds * rate; ++i) {
        double t = i / double(rate);
        p.seq = static_cast<uint16_t>(i);
        p.mode = (static_cast<int>(t) / 5) % 2;  // switch car/plane every 5 s
        p.steer = static_cast<int16_t>(32767 * std::sin(t * 1.5));
        p.pitch = static_cast<int16_t>(20000 * std::sin(t * 0.7));
        p.rudder = static_cast<int16_t>(15000 * std::sin(t * 2.3));
        p.throttle = static_cast<uint16_t>(32767 + 32767 * std::sin(t));
        p.brake = static_cast<uint16_t>(32767 + 32767 * std::cos(t));
        p.buttons = 1u << (static_cast<int>(t * 2) % 14);
        sendto(s, reinterpret_cast<const char*>(&p), sizeof p, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
        Sleep(1000 / rate);
    }
    std::printf("Done. The PC app should now return everything to center.\n");
    closesocket(s);
    WSACleanup();
    return 0;
}

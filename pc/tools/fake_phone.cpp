// Test sender: pretends to be the phone and sends a sweeping steering signal over UDP.
// Usage: fake_phone [pc-ip] [seconds] [--loss 0.1] [--burst 0.02] [--delay 20] [--jitter 10] [--reorder 0.05]
//                   [--dup 0.02] [--seed 1] [--tap-ms 400]
// Defaults: 127.0.0.1, 10 s, a clean network. The options send everything through the network simulator (tools/NetSim.h),
// so a bad Wi-Fi can be reproduced exactly: the same seed gives the same lost, late, reordered and doubled packets.
// --shooter-aim sends shooter-mode packets with the aim stick half-way right, nothing pressed (to watch the virtual mouse move).
// --tap-ms N presses button A for 50 ms every N ms (with the press counter), to watch taps survive the loss.
#include "NetSim.h"
#include "Protocol.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>

int main(int argc, char** argv) {
    const char* ip = "127.0.0.1";
    int seconds = 10, tapMs = 0, positional = 0; bool shooterAim = false;
    vs::sim::NetProfile prof;
    for (int i = 1; i < argc; ++i) {
        auto next = [&](const char* name) { if (i + 1 >= argc) { std::printf("%s needs a value\n", name); std::exit(2); } return argv[++i]; };
        if (!std::strcmp(argv[i], "--loss")) prof.loss = std::atof(next("--loss"));
        else if (!std::strcmp(argv[i], "--burst")) prof.burstEnter = std::atof(next("--burst"));
        else if (!std::strcmp(argv[i], "--delay")) prof.delayMs = std::atof(next("--delay"));
        else if (!std::strcmp(argv[i], "--jitter")) prof.jitterMs = std::atof(next("--jitter"));
        else if (!std::strcmp(argv[i], "--reorder")) prof.reorder = std::atof(next("--reorder"));
        else if (!std::strcmp(argv[i], "--dup")) prof.duplicate = std::atof(next("--dup"));
        else if (!std::strcmp(argv[i], "--seed")) prof.seed = static_cast<uint32_t>(std::atoi(next("--seed")));
        else if (!std::strcmp(argv[i], "--tap-ms")) tapMs = std::atoi(next("--tap-ms"));
        else if (!std::strcmp(argv[i], "--shooter-aim")) shooterAim = true;   // shooter mode, aim stick held to the right (no fire, no buttons)
        else if (positional == 0) { ip = argv[i]; ++positional; }
        else if (positional == 1) { seconds = std::atoi(argv[i]); ++positional; }
    }
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(vs::kDataPort);
    inet_pton(AF_INET, ip, &to.sin_addr);

    std::printf("Sending to %s:%u for %d s (loss %.0f%%, burst %.2f, delay %.0f+%.0f ms, reorder %.0f%%, dup %.0f%%, seed %u)...\n", ip, vs::kDataPort,
                seconds, prof.loss * 100, prof.burstEnter, prof.delayMs, prof.jitterMs, prof.reorder * 100, prof.duplicate * 100, prof.seed);
    vs::sim::NetSim sim(prof);
    struct Later { double at; std::vector<uint8_t> data; bool operator<(const Later& o) const { return at > o.at; } };
    std::priority_queue<Later> pending;
    auto nowMs = [] { return GetTickCount64() * 1.0; };
    const double start = nowMs();
    auto flush = [&](double t) {
        while (!pending.empty() && pending.top().at <= t) {
            sendto(s, reinterpret_cast<const char*>(pending.top().data.data()), static_cast<int>(pending.top().data.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
            pending.pop();
        }
    };

    vs::Packet p = vs::neutralPacket();
    const int rate = 120;
    uint16_t parity = 0; bool down = false;
    timeBeginPeriod(1);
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
        if (shooterAim) { p.mode = 2; p.steer = 0; p.pitch = 0; p.rudder = 16384; p.aimY = 0; p.throttle = 0; p.brake = 0; p.buttons = 0; }
        if (tapMs > 0) {   // a 50 ms press of A every tapMs
            bool want = (static_cast<int>(t * 1000) % tapMs) < 50;
            if (want && !down) parity ^= vs::BtnA;
            down = want;
            p.buttons = want ? vs::BtnA : 0; p.presses = parity;
        }
        std::vector<uint8_t> raw(reinterpret_cast<uint8_t*>(&p), reinterpret_cast<uint8_t*>(&p) + sizeof p);
        const double now = nowMs() - start;
        for (auto& d : sim.offer(now, raw)) pending.push({d.atMs, std::move(d.data)});
        // wait for the next tick, delivering whatever the simulated network lets out in the meantime
        const double due = (i + 1) * 1000.0 / rate;
        while (nowMs() - start < due) { flush(nowMs() - start); Sleep(1); }
    }
    flush(1e18);
    timeEndPeriod(1);
    std::printf("Done: %llu sent, %llu lost, %llu delayed past others, %llu doubled. The PC app should now return everything to center.\n",
                (unsigned long long)sim.sent(), (unsigned long long)sim.lost(), (unsigned long long)sim.reordered(), (unsigned long long)sim.duplicated());
    closesocket(s);
    WSACleanup();
    return 0;
}

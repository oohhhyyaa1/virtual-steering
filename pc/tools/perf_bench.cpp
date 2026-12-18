// Performance baseline for the PC side's hot paths. Prints numbers; it never fails the build (timings depend on the machine).
//   cmake --build build --config Release --target perf_bench && build/Release/perf_bench
#include "InputState.h"
#include "net/ProtocolV2.h"
#include "net/Session.h"
#include "telemetry/Impact.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
static double nowNs() { return std::chrono::duration<double, std::nano>(Clock::now().time_since_epoch()).count(); }

template <class F> static double perCallNs(int n, F f) {
    for (int i = 0; i < n / 10; ++i) f();   // warm up
    double t0 = nowNs();
    for (int i = 0; i < n; ++i) f();
    return (nowNs() - t0) / n;
}

int main() {
    std::printf("Virtual Steering PC hot-path baseline\n");
    vs::InputState st; vs::Packet p = vs::neutralPacket();
    st.submit(p, vs::Source::WiFi, "bench");

    volatile uint32_t sink = 0;
    std::printf("InputState::snapshot()          %8.0f ns/call\n", perCallNs(500000, [&] { sink = sink + st.snapshot().packet.buttons; }));
    uint16_t seq = 1;
    std::printf("InputState::submit()            %8.0f ns/call\n", perCallNs(500000, [&] { p.seq = ++seq; st.submit(p, vs::Source::WiFi, "bench"); }));

    std::vector<uint8_t> payload(64, 7);
    vs::v2::Message m; size_t used = 0;
    std::printf("v2 frame() 64-byte payload      %8.0f ns/call\n", perCallNs(200000, [&] { auto f = vs::v2::frame(vs::v2::Telemetry, 1, payload); sink = sink + f[0]; }));
    auto fr = vs::v2::frame(vs::v2::Telemetry, 1, payload);
    std::printf("v2 parse() 64-byte payload      %8.0f ns/call\n", perCallNs(200000, [&] { sink = sink + (vs::v2::parse(fr.data(), fr.size(), m, used) == vs::v2::Parse::Ok); }));
    uint8_t raw[24]; std::memcpy(raw, &p, 24);
    vs::Packet q;
    std::printf("v1 decode() input packet        %8.0f ns/call\n", perCallNs(2000000, [&] { sink = sink + vs::decode(raw, 24, q); }));
    vs::ImpactDetector det; double t = 0;
    std::printf("ImpactDetector::update()        %8.0f ns/call\n", perCallNs(500000, [&] { t += 0.004; sink = sink + (det.update(t, 0.1f, 0.2f) > 0); }));

    // Session::outgoing is what runs after every input packet (feedback, heartbeat, ...).
    vs::Hub hub; vs::InputState st2; vs::Session ses(hub, st2, vs::Source::WiFi);
    st2.submit(p, vs::Source::WiFi, "bench");
    std::vector<std::vector<uint8_t>> out;
    std::printf("Session::outgoing() (v1 phone)  %8.0f ns/call\n", perCallNs(200000, [&] { out.clear(); ses.outgoing(out); sink = sink + out.size(); }));

    // Contention: a network thread submitting while the output loop snapshots at ~250 Hz. What matters is the worst time the
    // output loop waited, because that is what could stall the virtual controller. 1 kHz is far above any real phone;
    // "flood" is a hostile or broken sender going as fast as it can.
    for (int mode = 0; mode < 3; ++mode) {   // 0 = no writer (the machine's own scheduling noise), 1 = 1 kHz, 2 = flood
        const bool flood = mode == 2;
        std::atomic<bool> stop{false};
        std::thread writer([&] {
            vs::Packet w = vs::neutralPacket(); uint16_t s = 0;
            while (!stop) {
                if (mode == 0) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); continue; }
                w.seq = ++s; st.submit(w, vs::Source::WiFi, "bench");
                if (!flood) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        std::vector<double> waits; waits.reserve(2000);
        for (int i = 0; i < 1500; ++i) {
            double t0 = nowNs(); sink = sink + st.snapshot().packet.buttons; waits.push_back(nowNs() - t0);
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        stop = true; writer.join();
        std::sort(waits.begin(), waits.end());
        std::printf("snapshot() with a %-14s writer: median %7.0f ns, p99 %9.0f ns, worst %9.0f ns\n", mode == 0 ? "no" : flood ? "flooding" : "1 kHz",
                    waits[waits.size() / 2], waits[size_t(waits.size() * 0.99)], waits.back());
    }
    return 0;
}

// Virtual Steering for Linux: the PC side without a window. Runs in a terminal, shows a live status panel,
// and turns the phone into a virtual Xbox 360 controller through uinput. Same protocol as the Windows app,
// so every phone app version connects (Wi-Fi, USB through adb, Bluetooth through BlueZ).
#include "InputState.h"
#include "Protocol.h"
#include "Screenshot.h"
#include "Version.h"
#include "feedback/ForceFeedback.h"
#include "linux/UinputPad.h"
#include "net/Net.h"
#include "net/Servers.h"
#include "net/Session.h"
#include "telemetry/Telemetry.h"

#include <unistd.h>
#include <cctype>
#include <csignal>
#include <filesystem>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

std::atomic<bool> g_quit{false};
void onSignal(int) { g_quit = true; }

const char* kVersion = VS_VERSION;

void usage() {
    std::printf(
        "Virtual Steering %s for Linux\n\n"
        "Usage: virtual-steering [options]\n"
        "  --telemetry outgauge|forza [port]  game data for the phone dashboard and rumble effects\n"
        "                                     (BeamNG.drive / Live for Speed: outgauge 4444, Forza: forza 5300)\n"
        "  --invert-pitch                     plane mode: invert pitch\n"
        "  --rudder-buttons                   plane mode: rudder on LB/RB instead of the right stick\n"
        "  --plain                            no live panel, just log lines (for services and logs)\n"
        "  --help\n\n"
        "The phone connects over Wi-Fi (tap Find my PC) or USB (adb, USB debugging on).\n"
        "If /dev/uinput can't be opened, see the Linux section of README.md.\n", kVersion);
}

std::string bar(float v, int width, bool centered) {
    std::string s(width, '-');
    if (centered) {
        int mid = width / 2, pos = mid + static_cast<int>(std::lround(v * mid));
        for (int i = std::min(mid, pos); i <= std::max(mid, pos) && i < width; ++i) s[i] = '#';
    } else {
        for (int i = 0; i < static_cast<int>(std::lround(v * width)) && i < width; ++i) s[i] = '#';
    }
    return "[" + s + "]";
}

const char* modeName(uint8_t m) { return m == 1 ? "Plane" : m == 2 ? "Shooter" : "Car"; }

} // namespace

int main(int argc, char** argv) {
    std::string telemetryType = "none";
    int telemetryPort = 0;
    vs::Mapping mapping;
    bool plain = !isatty(STDOUT_FILENO);
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--help" || a == "-h") { usage(); return 0; }
        else if (a == "--invert-pitch") mapping.invertPitch = true;
        else if (a == "--rudder-buttons") mapping.rudderOnRightStick = false;
        else if (a == "--plain") plain = true;
        else if (a == "--telemetry" && i + 1 < argc) {
            telemetryType = argv[++i];
            if (i + 1 < argc && std::isdigit(static_cast<unsigned char>(argv[i + 1][0]))) telemetryPort = std::atoi(argv[++i]);
            if (telemetryType != "outgauge" && telemetryType != "forza") { std::fprintf(stderr, "Unknown telemetry: %s\n", telemetryType.c_str()); return 2; }
        } else { std::fprintf(stderr, "Unknown option: %s\n\n", a.c_str()); usage(); return 2; }
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    vs::InputState state;
    vs::UinputPad pad;
    if (!pad.connect(&state)) { std::fprintf(stderr, "%s\n", pad.error().c_str()); return 1; }

    vs::TelemetryManager telemetry;
    vs::ForceFeedback ffb;
    vs::Hub hub;
    hub.telemetry = &telemetry;
    hub.ffb = &ffb;
    // Same folder as the Studio ($XDG_CONFIG_HOME or ~/.config)/VirtualSteering, so both apps share the paired phones.
    std::filesystem::path cfg = std::getenv("XDG_CONFIG_HOME") && *std::getenv("XDG_CONFIG_HOME")
        ? std::filesystem::path(std::getenv("XDG_CONFIG_HOME")) : std::filesystem::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config";
    cfg /= "VirtualSteering";
    std::error_code cfgEc;
    std::filesystem::create_directories(cfg, cfgEc);
    vs::TrustStore trust(cfg / "trusted_phones.txt");
    hub.trust = &trust;
    hub.head.load(cfg / "headtracking.txt");
    hub.devices.load(cfg / "devices.txt");
    for (int i = 1; i < argc; ++i) {
        // --pair: print a one-time code to type on the phone. --require-pairing / --allow-unpaired: switch the Wi-Fi policy.
        if (!std::strcmp(argv[i], "--pair")) std::printf("Pairing code (valid 10 minutes): %s\n", trust.beginPairing().c_str());
        else if (!std::strcmp(argv[i], "--require-pairing")) trust.setRequirePairing(true);
        else if (!std::strcmp(argv[i], "--allow-unpaired")) trust.setRequirePairing(false);
    }
    telemetry.select(0, telemetryType, telemetryPort);
    telemetry.start();

    vs::UdpServer udp; vs::TcpServer tcp; vs::Discovery disc; vs::AdbBridge adb;
    std::vector<vs::Worker*> workers = {&udp, &tcp, &disc, &adb};
#ifdef VS_HAVE_BLUEZ
    vs::BtServer bt;
    workers.push_back(&bt);
#endif
    for (auto* w : workers) w->start(state, hub);

    // Output loop: 250 Hz, neutral when the phone goes quiet (InputState's failsafe).
    std::thread output([&] {
        while (!g_quit) {
            state.outputLoop.begin();
            pad.update(state.snapshot().packet, mapping);
            state.outputLoop.end();
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        pad.update(vs::neutralPacket(), mapping);
    });

    const std::string host = vs::hostName();
    std::string lastLog;
    std::vector<std::string> lastStatus(workers.size());
    if (plain) std::printf("Virtual Steering %s for Linux on %s: virtual Xbox 360 controller ready\n", kVersion, host.c_str());
    else std::printf("\033[?25l");   // hide the cursor while the panel redraws
    int tick = 0;
    vs::ShotWorker shotWorker;   // after hub: joined first on exit
    while (!g_quit) {
        if (!shotWorker.busy() && hub.takeShotRequest()) {
            shotWorker.start([&hub] {
                auto data = std::make_shared<std::vector<uint8_t>>();
                std::string name; std::wstring path;
                bool ok = vs::captureScreenshot(*data, name, path);
                hub.setShot(ok, name, data);
                std::printf(ok ? "\nScreenshot saved: %s\n" : "\nScreenshot failed: install grim (Wayland), scrot or ImageMagick%s\n", name.c_str());
            });
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (++tick % 3) continue;

        vs::Snapshot s = state.snapshot();
        vs::PhoneInfo ph = hub.phone();
        auto ips = vs::localIPv4Addresses();
        std::string ipText;
        for (auto& ip : ips) ipText += (ipText.empty() ? "" : ", ") + ip;
        const vs::Packet& p = s.packet;
        std::string phone = s.live ? std::string(vs::sourceName(s.source)) + " · " + modeName(p.mode) +
                                     " · " + std::to_string(static_cast<int>(s.packetsPerSec)) + " Hz" +
                                     (ph.pingMs >= 0 ? " · ping " + std::to_string(ph.pingMs) + " ms" : "") +
                                     (ph.appVersion.empty() ? "" : " · app " + ph.appVersion)
                                   : "waiting for the phone";
        if (plain) {
            for (size_t i = 0; i < workers.size(); ++i) {   // listener problems (port busy, adb missing) must show up in logs too
                std::string st = workers[i]->status();
                if (st != lastStatus[i]) { std::printf("%s %s\n", workers[i]->ok() ? "OK  " : "WARN", st.c_str()); lastStatus[i] = st; }
            }
            if (phone != lastLog && (s.live || lastLog.empty() || lastLog.find("waiting") == std::string::npos)) {
                std::printf("Phone: %s\n", phone.c_str());
                std::fflush(stdout);
                lastLog = phone;
            }
            continue;
        }
        const bool shooter = p.mode == 2;
        std::printf("\033[H\033[2J");
        std::printf("\033[1;36m  VIRTUAL STEERING %s\033[0m  ·  Linux  ·  %s\n", kVersion, host.c_str());
        std::printf("  \033[2m────────────────────────────────────────────────────────────\033[0m\n");
        std::printf("  Controller   \033[32m●\033[0m Xbox 360 pad (uinput)\n");
        std::printf("  Phone        %s%s\033[0m %s\n", s.live ? "\033[32m" : "\033[33m", s.live ? "●" : "○", phone.c_str());
        std::printf("  This PC      %s\n", ipText.empty() ? "no network" : ipText.c_str());
        std::printf("  \033[2m────────────────────────────────────────────────────────────\033[0m\n");
        for (auto* w : workers) std::printf("  %s %s\033[0m\n", w->ok() ? "\033[32m●" : "\033[33m○", w->status().c_str());
        auto ti = telemetry.info();
        if (telemetryType != "none") std::printf("  %s Telemetry: %s\033[0m\n", ti.receiving ? "\033[32m●" : "\033[33m○", ti.state.c_str());
        std::printf("  \033[2m────────────────────────────────────────────────────────────\033[0m\n");
        float sx = s.live ? p.steer / 32767.f : 0;
        std::printf("  %-9s %s %+4d%%\n", shooter ? "Move X" : p.mode == 1 ? "Roll" : "Steer", bar(sx, 30, true).c_str(), int(std::lround(sx * 100)));
        if (p.mode != 0) std::printf("  %-9s %s %+4d%%\n", shooter ? "Move Y" : "Pitch", bar(p.pitch / 32767.f, 30, true).c_str(), int(std::lround(p.pitch / 327.67f)));
        if (shooter) std::printf("  %-9s %s %s\n", "Aim", bar(p.rudder / 32767.f, 14, true).c_str(), bar(p.aimY / 32767.f, 14, true).c_str());
        std::printf("  %-9s %s %3d%%\n", shooter ? "Fire" : p.mode == 1 ? "Throttle" : "Gas", bar(p.throttle / 65535.f, 30, false).c_str(), p.throttle * 100 / 65535);
        std::printf("  %-9s %s %3d%%\n", shooter ? "Aim (ADS)" : "Brake", bar(p.brake / 65535.f, 30, false).c_str(), p.brake * 100 / 65535);
        std::printf("  Rumble    %s\n", bar(std::max(state.rumbleLarge(), state.rumbleSmall()) / 255.f, 30, false).c_str());
        std::printf("\n  \033[2mCtrl+C to quit\033[0m\n");
        std::fflush(stdout);
    }
    if (!plain) std::printf("\033[?25h\n");
    for (auto* w : workers) w->stop();
    telemetry.stop();
    output.join();
    return 0;
}

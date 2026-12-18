// Linux end-to-end test (run as root in CI, with virtual-steering already running):
// sends phone packets over UDP, reads the virtual Xbox pad back like a game would, and plays a rumble effect
// on it to check that the rumble comes back to the "phone". Exits non-zero on the first failure.
#include "Protocol.h"

#include <linux/input.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } else std::printf("ok   %s\n", #c); } while (0)

static int findPad() {
    DIR* d = opendir("/dev/input");
    if (!d) return -1;
    while (dirent* e = readdir(d)) {
        if (std::strncmp(e->d_name, "event", 5) != 0) continue;
        std::string path = std::string("/dev/input/") + e->d_name;
        int fd = open(path.c_str(), O_RDWR);
        if (fd < 0) continue;
        char name[128] = {};
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (std::strcmp(name, "Microsoft X-Box 360 pad") == 0) { closedir(d); return fd; }
        close(fd);
    }
    closedir(d);
    return -1;
}

static int absValue(int fd, int code) { input_absinfo a{}; ioctl(fd, EVIOCGABS(code), &a); return a.value; }
static bool key(int fd, int code) { unsigned char k[KEY_MAX / 8 + 1] = {}; ioctl(fd, EVIOCGKEY(sizeof k), k); return k[code / 8] & (1 << (code % 8)); }

int main() {
    int pad = -1;
    for (int i = 0; i < 50 && pad < 0; ++i) { pad = findPad(); if (pad < 0) std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
    CHECK(pad >= 0);
    if (pad < 0) return 1;

    int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(vs::kDataPort);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    timeval tv{0, 200000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    uint16_t seq = 1;   // like a phone: every packet has the next sequence number (repeats are dropped as stale)
    auto send = [&](vs::Packet p, int ms) {
        for (int t = 0; t < ms; t += 8) {
            p.seq = seq++;
            sendto(s, &p, sizeof p, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    };

    // Shooter: move, aim on both axes, fire, jump + run.
    vs::Packet p = vs::neutralPacket();
    p.mode = 2; p.steer = 10000; p.pitch = 20000; p.rudder = -12000; p.aimY = 16384; p.throttle = 65535; p.buttons = vs::BtnA | vs::BtnLThumb;
    send(p, 300);
    CHECK(absValue(pad, ABS_X) == 10000);
    CHECK(absValue(pad, ABS_Y) == -20000);   // evdev Y grows downward
    CHECK(absValue(pad, ABS_RX) == -12000);
    CHECK(absValue(pad, ABS_RY) == -16384);
    CHECK(absValue(pad, ABS_RZ) == 255);
    CHECK(key(pad, BTN_SOUTH) && key(pad, BTN_THUMBL));

    // Car packet from an older phone: the old reserved slot must not move the right stick.
    vs::Packet c = vs::neutralPacket();
    c.mode = 0; c.steer = -32767; c.brake = 32768; c.aimY = 0; c.buttons = vs::BtnDUp;
    send(c, 300);
    CHECK(absValue(pad, ABS_X) == -32767);
    CHECK(absValue(pad, ABS_RY) == 0);
    CHECK(absValue(pad, ABS_Z) == 128);
    CHECK(absValue(pad, ABS_HAT0Y) == -1);
    CHECK(!key(pad, BTN_SOUTH));

    // Rumble: a game uploads and plays an effect; the app must send it back to the phone (v1 FEEDBACK).
    ff_effect fx{};
    fx.type = FF_RUMBLE;
    fx.id = -1;
    fx.u.rumble.strong_magnitude = 0xC000;
    fx.u.rumble.weak_magnitude = 0x4000;
    fx.replay.length = 2000;
    CHECK(ioctl(pad, EVIOCSFF, &fx) >= 0);
    input_event play{};
    play.type = EV_FF; play.code = static_cast<uint16_t>(fx.id); play.value = 1;
    CHECK(write(pad, &play, sizeof play) == static_cast<ssize_t>(sizeof play));
    bool gotRumble = false;
    for (int i = 0; i < 60 && !gotRumble; ++i) {
        c.seq = seq++;
        sendto(s, &c, sizeof c, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
        uint8_t buf[64];
        ssize_t n = recv(s, buf, sizeof buf, 0);
        if (n == vs::kFeedbackSize && buf[0] == 'V' && buf[1] == 'F' && buf[2] >= 0x40) gotRumble = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(gotRumble);

    // Wi-Fi failsafe: a short dropout keeps the controls where they are, a real one (over 0.7 s) lets go.
    const int held = absValue(pad, ABS_X);
    CHECK(held != 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(350));
    CHECK(absValue(pad, ABS_X) == held);
    std::this_thread::sleep_for(std::chrono::milliseconds(650));
    CHECK(absValue(pad, ABS_X) == 0);

    std::printf(g_fail ? "SOME FAILED\n" : "ALL PASSED\n");
    return g_fail ? 1 : 0;
}

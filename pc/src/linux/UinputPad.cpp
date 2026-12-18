#include "linux/UinputPad.h"
#include "InputState.h"

#include <linux/uinput.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>

namespace vs {

namespace {

// Event codes, in the same order as UinputPad::last_.
enum Slot { LX, LY, RX, RY, LT, RT, HATX, HATY, A, B, X, Y, TL, TR, SELECT, START, THUMBL, THUMBR, SLOTS };
constexpr int kAbs[] = {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y};
constexpr int kBtn[] = {BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_THUMBL, BTN_THUMBR};
// Xbox layout: X is the left face button (BTN_NORTH / BTN_X in the xpad driver), Y the top one (BTN_WEST / BTN_Y).
static_assert(BTN_NORTH == BTN_X && BTN_WEST == BTN_Y, "xpad naming");

int clampStick(int v) { return std::clamp(v, -32767, 32767); }

} // namespace

UinputPad::~UinputPad() {
    running_ = false;
    if (ff_.joinable()) ff_.join();
    if (fd_ >= 0) { ioctl(fd_, UI_DEV_DESTROY); close(fd_); }
}

bool UinputPad::connect(InputState* rumbleSink) {
    sink_ = rumbleSink;
    fd_ = open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);   // adb must not inherit the controller
    if (fd_ < 0) {
        error_ = "Cannot open /dev/uinput. Run: sudo modprobe uinput, then install linux/99-virtual-steering.rules "
                 "(see README) or start this app with sudo.";
        return false;
    }
    // Every capability must register, or the device would appear with missing buttons/axes and fail silently.
    bool setup = ioctl(fd_, UI_SET_EVBIT, EV_KEY) >= 0;
    for (int b : kBtn) setup = setup && ioctl(fd_, UI_SET_KEYBIT, b) >= 0;
    setup = setup && ioctl(fd_, UI_SET_KEYBIT, BTN_MODE) >= 0 && ioctl(fd_, UI_SET_EVBIT, EV_ABS) >= 0 &&
            ioctl(fd_, UI_SET_EVBIT, EV_FF) >= 0 && ioctl(fd_, UI_SET_FFBIT, FF_RUMBLE) >= 0;
    for (int a : kAbs) {
        setup = setup && ioctl(fd_, UI_SET_ABSBIT, a) >= 0;
        uinput_abs_setup s{};
        s.code = static_cast<uint16_t>(a);
        if (a == ABS_Z || a == ABS_RZ) { s.absinfo.minimum = 0; s.absinfo.maximum = 255; }
        else if (a == ABS_HAT0X || a == ABS_HAT0Y) { s.absinfo.minimum = -1; s.absinfo.maximum = 1; }
        else { s.absinfo.minimum = -32768; s.absinfo.maximum = 32767; s.absinfo.fuzz = 16; s.absinfo.flat = 128; }
        setup = setup && ioctl(fd_, UI_ABS_SETUP, &s) >= 0;
    }
    if (!setup) {
        error_ = "Could not configure the virtual controller (uinput rejected a capability).";
        close(fd_);
        fd_ = -1;
        return false;
    }
    uinput_setup u{};
    u.id.bustype = BUS_USB;
    u.id.vendor = 0x045e;    // Microsoft
    u.id.product = 0x028e;   // Xbox 360 Controller
    u.id.version = 0x0114;
    std::strncpy(u.name, "Microsoft X-Box 360 pad", UINPUT_MAX_NAME_SIZE - 1);
    u.ff_effects_max = 16;
    if (ioctl(fd_, UI_DEV_SETUP, &u) < 0 || ioctl(fd_, UI_DEV_CREATE) < 0) {
        error_ = "Could not create the virtual controller (uinput refused it).";
        close(fd_);
        fd_ = -1;
        return false;
    }
    running_ = true;
    ff_ = std::thread([this] { rumbleLoop(); });
    return true;
}

void UinputPad::update(const Packet& p, const Mapping& m) {
    if (fd_ < 0) return;
    int v[SLOTS] = {};
    const bool shooter = p.mode == static_cast<uint8_t>(Mode::Shooter);
    v[LX] = clampStick(p.steer);
    // evdev Y axes grow downward (like the xpad driver), the protocol's grow upward.
    v[LY] = -clampStick(shooter ? p.pitch : (m.invertPitch ? -p.pitch : p.pitch));
    if (shooter) { v[RX] = clampStick(p.rudder); v[RY] = -clampStick(p.aimY); }
    else if (m.rudderOnRightStick) v[RX] = clampStick(p.rudder);
    v[RT] = p.throttle >> 8;
    v[LT] = p.brake >> 8;
    uint32_t b = p.buttons;
    if (!shooter && !m.rudderOnRightStick) {
        if (p.rudder < -16000) b |= BtnLB;
        if (p.rudder > 16000) b |= BtnRB;
    }
    v[HATX] = (b & BtnDRight ? 1 : 0) - (b & BtnDLeft ? 1 : 0);
    v[HATY] = (b & BtnDDown ? 1 : 0) - (b & BtnDUp ? 1 : 0);
    const uint32_t bits[] = {BtnA, BtnB, BtnX, BtnY, BtnLB, BtnRB, BtnBack, BtnStart, BtnLThumb, BtnRThumb};
    for (int i = 0; i < 10; ++i) v[A + i] = (b & bits[i]) ? 1 : 0;

    input_event ev[SLOTS + 1] = {};
    int n = 0;
    for (int i = 0; i < SLOTS; ++i) {
        if (!first_ && v[i] == last_[i]) continue;
        ev[n].type = i < A ? EV_ABS : EV_KEY;
        ev[n].code = static_cast<uint16_t>(i < A ? kAbs[i] : kBtn[i - A]);
        ev[n].value = v[i];
        last_[i] = v[i];
        ++n;
    }
    first_ = false;
    if (n == 0) return;
    ev[n].type = EV_SYN; ev[n].code = SYN_REPORT; ++n;
    std::lock_guard lock(writeMu_);
    const size_t want = sizeof(input_event) * n;
    ssize_t got = write(fd_, ev, want);
    if (got < 0 && errno == EINTR) got = write(fd_, ev, want);
    if (got != static_cast<ssize_t>(want)) {
        // EAGAIN just means the queue is full for a moment; the next report carries the newest state. Anything else
        // means the device is gone or broken: say so once instead of staying silent.
        // A report written in part is rare; forget the cache so the next update re-sends every axis.
        first_ = true;
        if (!(got < 0 && errno == EAGAIN) && !writeFailedLogged_.exchange(true))
            std::fprintf(stderr, "virtual controller write failed: %s\n", got < 0 ? std::strerror(errno) : "short write");
    } else writeFailedLogged_ = false;
}

// Games upload rumble effects and start/stop them; we turn the playing ones into the phone's two motors.
void UinputPad::rumbleLoop() {
    using Clock = std::chrono::steady_clock;
    struct Effect { uint16_t strong = 0, weak = 0; int lengthMs = 0; bool playing = false; Clock::time_point until{}; };
    std::map<int, Effect> fx;
    while (running_) {
        pollfd pf{fd_, POLLIN, 0};
        if (poll(&pf, 1, 20) > 0) {
            input_event e;
            while (read(fd_, &e, sizeof e) == static_cast<ssize_t>(sizeof e)) {
                if (e.type == EV_UINPUT && e.code == UI_FF_UPLOAD) {
                    uinput_ff_upload up{};
                    up.request_id = static_cast<uint32_t>(e.value);
                    if (ioctl(fd_, UI_BEGIN_FF_UPLOAD, &up) < 0) continue;
                    Effect& f = fx[up.effect.id];
                    if (up.effect.type == FF_RUMBLE) {
                        f.strong = up.effect.u.rumble.strong_magnitude;
                        f.weak = up.effect.u.rumble.weak_magnitude;
                    }
                    f.lengthMs = up.effect.replay.length;
                    up.retval = 0;
                    ioctl(fd_, UI_END_FF_UPLOAD, &up);
                } else if (e.type == EV_UINPUT && e.code == UI_FF_ERASE) {
                    uinput_ff_erase er{};
                    er.request_id = static_cast<uint32_t>(e.value);
                    if (ioctl(fd_, UI_BEGIN_FF_ERASE, &er) < 0) continue;
                    fx.erase(static_cast<int>(er.effect_id));
                    er.retval = 0;
                    ioctl(fd_, UI_END_FF_ERASE, &er);
                } else if (e.type == EV_FF && e.code != FF_GAIN) {
                    auto it = fx.find(e.code);
                    if (it == fx.end()) continue;
                    it->second.playing = e.value > 0;
                    it->second.until = it->second.lengthMs > 0 ? Clock::now() + std::chrono::milliseconds(it->second.lengthMs)
                                                               : Clock::time_point::max();
                }
            }
        }
        // Mix the playing effects into the two motors (0..255), like XInput's large / small motor.
        unsigned strong = 0, weak = 0;
        auto now = Clock::now();
        for (auto& [id, f] : fx) {
            if (f.playing && now >= f.until) f.playing = false;
            if (!f.playing) continue;
            strong = std::max<unsigned>(strong, f.strong >> 8);
            weak = std::max<unsigned>(weak, f.weak >> 8);
        }
        if (sink_) sink_->setRumble(static_cast<uint8_t>(strong), static_cast<uint8_t>(weak));
    }
}

} // namespace vs

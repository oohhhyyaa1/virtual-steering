// Linux: the virtual mouse through its own uinput device ("Virtual Steering mouse"). Every ioctl and write is checked; a failed write is
// reported once on stderr, and a device that cannot be created is reported to the caller instead of being silently ignored.
#include "MouseOut.h"

#include <linux/uinput.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace vs {

namespace {
class UinputMouse : public MouseSink {
public:
    ~UinputMouse() override { if (fd_ >= 0) { ioctl(fd_, UI_DEV_DESTROY); close(fd_); } }
    bool open(std::string* err) {
        fd_ = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd_ < 0) { if (err) *err = "Cannot open /dev/uinput for the virtual mouse (same requirement as the virtual controller)."; return false; }
        bool ok = ioctl(fd_, UI_SET_EVBIT, EV_KEY) >= 0 && ioctl(fd_, UI_SET_EVBIT, EV_REL) >= 0 && ioctl(fd_, UI_SET_RELBIT, REL_X) >= 0 &&
                  ioctl(fd_, UI_SET_RELBIT, REL_Y) >= 0;
        for (int b : {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA}) ok = ok && ioctl(fd_, UI_SET_KEYBIT, b) >= 0;
        uinput_setup u{};
        u.id.bustype = BUS_USB; u.id.vendor = 0x1209; u.id.product = 0x5654;   // pid.codes test ids, like the keyboard
        std::strncpy(u.name, "Virtual Steering mouse", UINPUT_MAX_NAME_SIZE - 1);
        ok = ok && ioctl(fd_, UI_DEV_SETUP, &u) >= 0 && ioctl(fd_, UI_DEV_CREATE) >= 0;
        if (!ok) { if (err) *err = std::string("Could not create the virtual mouse: ") + std::strerror(errno); ::close(fd_); fd_ = -1; return false; }
        return true;
    }
    void move(int dx, int dy) override {
        input_event ev[3] = {};
        int n = 0;
        if (dx) { ev[n].type = EV_REL; ev[n].code = REL_X; ev[n].value = dx; ++n; }
        if (dy) { ev[n].type = EV_REL; ev[n].code = REL_Y; ev[n].value = dy; ++n; }
        ev[n].type = EV_SYN; ev[n].code = SYN_REPORT; ++n;
        emit(ev, n);
    }
    void button(int id, bool down) override {
        static const int codes[kMouseButtons] = {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA};
        if (id < 0 || id >= kMouseButtons) return;
        input_event ev[2] = {};
        ev[0].type = EV_KEY; ev[0].code = static_cast<uint16_t>(codes[id]); ev[0].value = down ? 1 : 0;
        ev[1].type = EV_SYN; ev[1].code = SYN_REPORT;
        emit(ev, 2);
    }

private:
    void emit(const input_event* ev, int n) {
        const size_t bytes = sizeof(input_event) * static_cast<size_t>(n);
        ssize_t w = write(fd_, ev, bytes);
        if (w < 0 && errno == EINTR) w = write(fd_, ev, bytes);
        if (w != static_cast<ssize_t>(bytes) && !logged_) { logged_ = true; std::fprintf(stderr, "virtual mouse: write failed (%s)\n", w < 0 ? std::strerror(errno) : "short write"); }
    }
    int fd_ = -1;
    bool logged_ = false;
};
} // namespace

std::unique_ptr<MouseSink> makeSystemMouse(std::string* err) {
    auto m = std::make_unique<UinputMouse>();
    if (!m->open(err)) return nullptr;
    return m;
}

} // namespace vs

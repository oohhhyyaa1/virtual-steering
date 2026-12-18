// Linux: keyboard output through a uinput virtual keyboard, key bindings saved in the config folder.
#include "Keyboard.h"
#include "Platform.h"
#include "linux/VkKeys.h"

#include <linux/uinput.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstring>
#include <fstream>
#include <mutex>

namespace vs {

namespace {
std::filesystem::path keysFile() { return platform::configDir() / "keys.txt"; }

// One virtual keyboard for the whole app, created on first use.
int keyboardFd() {
    static std::once_flag once;
    static int fd = -1;
    std::call_once(once, [] {
        int f = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (f < 0) return;
        ioctl(f, UI_SET_EVBIT, EV_KEY);
        int n; const VkKey* t = vkTable(n);
        for (int i = 0; i < n; ++i) ioctl(f, UI_SET_KEYBIT, t[i].code);
        uinput_setup u{};
        u.id.bustype = BUS_USB; u.id.vendor = 0x1209; u.id.product = 0x5653;   // pid.codes test ids, "VS"
        std::strncpy(u.name, "Virtual Steering keyboard", UINPUT_MAX_NAME_SIZE - 1);
        if (ioctl(f, UI_DEV_SETUP, &u) < 0 || ioctl(f, UI_DEV_CREATE) < 0) { close(f); return; }
        fd = f;
    });
    return fd;
}
}

void KeyMap::load(const std::wstring&) {
    setDefaults();
    std::ifstream f(keysFile());
    int m, a, v;
    while (f >> m >> a >> v)
        if (m >= 0 && m < 2 && a >= 0 && a < kKeyActionCount && v >= 0 && v < 256) vk[m][a] = static_cast<uint16_t>(v);
}

void KeyMap::save(const std::wstring&) const {
    std::error_code ec;
    std::filesystem::create_directories(keysFile().parent_path(), ec);
    std::ofstream f(keysFile());
    for (int m = 0; m < 2; ++m)
        for (int a = 0; a < kKeyActionCount; ++a) f << m << ' ' << a << ' ' << vk[m][a] << '\n';
}

std::string keyName(uint16_t vk) {
    if (!vk) return "-";
    if (const VkKey* k = vkFind(vk)) return k->name;
    return "Key " + std::to_string(vk);
}

void KeyboardOut::set(uint16_t vk, bool down) {
    if (!vk || vk > 255 || down_[vk] == down) return;
    down_[vk] = down;
    const VkKey* k = vkFind(vk);
    int fd = keyboardFd();
    if (!k || fd < 0) return;
    input_event ev[2] = {};
    ev[0].type = EV_KEY; ev[0].code = k->code; ev[0].value = down ? 1 : 0;
    ev[1].type = EV_SYN; ev[1].code = SYN_REPORT;
    (void)!write(fd, ev, sizeof ev);
}

} // namespace vs

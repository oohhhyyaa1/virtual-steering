// Linux: Bluetooth (RFCOMM, Serial Port Profile) through BlueZ. We register an SPP profile with BlueZ over
// D-Bus (org.bluez.ProfileManager1); BlueZ advertises it, accepts the phone and hands us the connected socket
// in Profile1.NewConnection. The data loop is the same as the Windows BtServer.
#include "net/Servers.h"
#include "net/Session.h"
#include "net/Sock.h"

#include <systemd/sd-bus.h>
#include <fcntl.h>

#include <atomic>
#include <string>

namespace vs {

namespace {

constexpr const char* kPath = "/org/virtualsteering/spp";
constexpr const char* kSpp = "00001101-0000-1000-8000-00805f9b34fb";

struct BtState {
    int pendingFd = -1;          // newest connection from BlueZ, picked up by the data loop
    std::string pendingDevice;
};

int onRelease(sd_bus_message* m, void*, sd_bus_error*) { return sd_bus_reply_method_return(m, ""); }

int onNewConnection(sd_bus_message* m, void* user, sd_bus_error*) {
    auto* st = static_cast<BtState*>(user);
    const char* device = nullptr;
    int fd = -1;
    if (sd_bus_message_read(m, "oh", &device, &fd) < 0) return sd_bus_reply_method_return(m, "");
    // The fd belongs to the message: keep our own copy (close-on-exec, so adb never inherits it).
    int mine = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    if (mine >= 0) {
        if (st->pendingFd >= 0) close(st->pendingFd);
        st->pendingFd = mine;
        st->pendingDevice = device ? device : "";
    }
    return sd_bus_reply_method_return(m, "");
}

int onRequestDisconnection(sd_bus_message* m, void*, sd_bus_error*) { return sd_bus_reply_method_return(m, ""); }

const sd_bus_vtable kVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Release", "", "", onRelease, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("NewConnection", "oha{sv}", "", onNewConnection, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestDisconnection", "o", "", onRequestDisconnection, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END,
};

// "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF" -> "AA:BB:CC:DD:EE:FF"
std::string address(const std::string& devPath) {
    auto p = devPath.rfind("dev_");
    if (p == std::string::npos) return "phone";
    std::string a = devPath.substr(p + 4);
    for (auto& c : a) if (c == '_') c = ':';
    return a;
}

bool registerProfile(sd_bus* bus, std::string& err) {
    sd_bus_message* call = nullptr;
    sd_bus_message* reply = nullptr;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    int r = sd_bus_message_new_method_call(bus, &call, "org.bluez", "/org/bluez", "org.bluez.ProfileManager1", "RegisterProfile");
    if (r >= 0) r = sd_bus_message_append(call, "os", kPath, kSpp);
    if (r >= 0) r = sd_bus_message_open_container(call, 'a', "{sv}");
    auto str = [&](const char* k, const char* v) {
        if (r >= 0) r = sd_bus_message_append(call, "{sv}", k, "s", v);
    };
    auto boolean = [&](const char* k, int v) {
        if (r >= 0) r = sd_bus_message_append(call, "{sv}", k, "b", v);
    };
    str("Name", "Virtual Steering");
    str("Role", "server");
    boolean("RequireAuthentication", 0);
    boolean("RequireAuthorization", 0);
    boolean("AutoConnect", 0);
    if (r >= 0) r = sd_bus_message_close_container(call);
    if (r >= 0) r = sd_bus_call(bus, call, 3000000, &e, &reply);
    if (r < 0) err = e.message ? e.message : "BlueZ refused the profile";
    sd_bus_error_free(&e);
    sd_bus_message_unref(reply);
    sd_bus_message_unref(call);
    return r >= 0;
}

} // namespace

void BtServer::run() {
    sd_bus* bus = nullptr;
    if (sd_bus_open_system(&bus) < 0) { setStatus("Bluetooth off (no system D-Bus)", false); return; }
    BtState st;
    sd_bus_slot* slot = nullptr;
    std::string err;
    if (sd_bus_add_object_vtable(bus, &slot, kPath, "org.bluez.Profile1", kVtable, &st) < 0 || !registerProfile(bus, err)) {
        setStatus(err.empty() ? "Bluetooth unavailable (is bluetoothd running?)" : "Bluetooth: " + err, false);
        sd_bus_slot_unref(slot);
        sd_bus_unref(bus);
        return;
    }

    auto pump = [&](uint64_t waitUs) {
        while (sd_bus_process(bus, nullptr) > 0) {}
        if (waitUs) sd_bus_wait(bus, waitUs);
        while (sd_bus_process(bus, nullptr) > 0) {}
    };

    while (running()) {
        setStatus("Bluetooth ready: pair the phone with this PC, then pick it in the app", true);
        pump(200000);
        if (st.pendingFd < 0) continue;
        int c = st.pendingFd;
        st.pendingFd = -1;
        setNonBlocking(c);
        const std::string peer = "Bluetooth " + address(st.pendingDevice);
        setStatus("Phone connected over Bluetooth", true);

        FrameSplitter dec;
        Session session(*hub_, *state_, Source::Bluetooth);
        std::vector<std::vector<uint8_t>> out;
        uint8_t buf[1024];
        bool dead = false;
        while (running() && !dead) {
            pump(0);
            if (st.pendingFd >= 0) break;   // the phone app reconnected: switch to the new link
            int r = waitReadable(c, 20);
            if (r < 0) break;
            if (r == 0) continue;
            ssize_t n = recv(c, buf, sizeof buf, 0);
            if (n <= 0) break;   // phone closed the link
            bool gotPacket = false;
            dec.feed(buf, static_cast<size_t>(n),
                [&](const Packet& p) { state_->submit(p, Source::Bluetooth, peer); gotPacket = true; },
                [&](const v2::Message& m) { session.onMessage(m); });
            if (!gotPacket) continue;
            out.clear();
            session.outgoing(out);
            if (out.empty()) continue;
            std::vector<uint8_t> all;   // one write per round: each write is its own radio frame
            for (auto& f : out) all.insert(all.end(), f.begin(), f.end());
            if (!trySend(c, all.data(), static_cast<int>(all.size()))) dead = true;
        }
        session.reset();
        close(c);
    }
    if (st.pendingFd >= 0) close(st.pendingFd);
    sd_bus_call_method(bus, "org.bluez", "/org/bluez", "org.bluez.ProfileManager1", "UnregisterProfile", nullptr, nullptr, "o", kPath);
    sd_bus_slot_unref(slot);
    sd_bus_unref(bus);
}

} // namespace vs

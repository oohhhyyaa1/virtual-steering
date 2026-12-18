#include "net/Net.h"

#include "net/Sock.h"
#ifdef _WIN32
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace vs {

#ifdef _WIN32
bool winsockInit() {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
}

std::vector<std::string> localIPv4Addresses() {
    std::vector<std::string> out;
    ULONG size = 16 * 1024;
    std::vector<uint8_t> buf(size);
    auto* addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    if (GetAdaptersAddresses(AF_INET, flags, nullptr, addrs, &size) == ERROR_BUFFER_OVERFLOW) {
        buf.resize(size);
        addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
    }
    if (GetAdaptersAddresses(AF_INET, flags, nullptr, addrs, &size) != NO_ERROR) return out;
    for (auto* a = addrs; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            char ip[INET_ADDRSTRLEN] = {};
            auto* sin = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr);
            inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof ip);
            std::string s = ip;
            if (s.rfind("169.254.", 0) == 0) continue;  // link-local, useless
            out.push_back(s);
        }
    }
    return out;
}
#else
bool winsockInit() { return true; }

std::vector<std::string> localIPv4Addresses() {
    std::vector<std::string> out;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    for (auto* a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
        if (!(a->ifa_flags & IFF_UP) || (a->ifa_flags & IFF_LOOPBACK)) continue;
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, ip, sizeof ip);
        std::string s = ip;
        if (s.rfind("169.254.", 0) == 0) continue;
        out.push_back(s);
    }
    freeifaddrs(list);
    return out;
}
#endif

std::string hostName() {
    char name[256] = {};
    if (gethostname(name, sizeof name) != 0) return "PC";
    return name;
}

void StreamDecoder::feed(const uint8_t* data, size_t len, const std::function<void(const Packet&)>& onPacket) {
    buf_.insert(buf_.end(), data, data + len);
    size_t i = 0;
    while (buf_.size() - i >= kPacketSize) {
        Packet p;
        if (decode(buf_.data() + i, kPacketSize, p)) {
            onPacket(p);
            i += kPacketSize;
        } else {
            ++i;  // misaligned: slide one byte until the magic lines up
        }
    }
    buf_.erase(buf_.begin(), buf_.begin() + i);
}

void Worker::start(InputState& state, Hub& hub) {
    state_ = &state;
    hub_ = &hub;
    running_ = true;
    thread_ = std::thread([this] { run(); });
}

void Worker::stop() {
    if (!running_.exchange(false)) return;
    interrupt();
    if (thread_.joinable()) thread_.join();
}

std::string Worker::status() {
    std::lock_guard lock(mu_);
    return status_;
}

void Worker::setStatus(std::string text, bool ok) {
    std::lock_guard lock(mu_);
    status_ = std::move(text);
    ok_ = ok;
}

int waitReadable(uintptr_t sock, int timeoutMs) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(static_cast<SOCKET>(sock), &set);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    return select(static_cast<int>(sock) + 1, &set, nullptr, nullptr, &tv);   // Windows ignores the first argument
}

} // namespace vs

namespace vs {

#ifdef _WIN32
void setNonBlocking(uintptr_t sock) {
    u_long on = 1;
    ioctlsocket(static_cast<SOCKET>(sock), FIONBIO, &on);
}

bool trySend(uintptr_t sock, const void* data, int len) {
    int r = send(static_cast<SOCKET>(sock), static_cast<const char*>(data), len, 0);
    return r != SOCKET_ERROR || WSAGetLastError() == WSAEWOULDBLOCK;
}
#else
void setNonBlocking(uintptr_t sock) {
    int fd = static_cast<int>(sock);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
}

bool trySend(uintptr_t sock, const void* data, int len) {
    ssize_t r = send(static_cast<int>(sock), data, static_cast<size_t>(len), MSG_NOSIGNAL);
    return r >= 0 || errno == EAGAIN || errno == EWOULDBLOCK;
}
#endif

} // namespace vs

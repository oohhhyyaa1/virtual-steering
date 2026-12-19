#include "net/OpenTrack.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "net/Sock.h"

namespace vs {

void encodeOpenTrack(double yaw, double pitch, double roll, uint8_t out[48]) {
    const double v[6] = {0.0, 0.0, 0.0, yaw, pitch, roll};
    // OpenTrack reads little-endian doubles; every platform this app runs on is little-endian.
    std::memcpy(out, v, 48);
}

OpenTrackOut::~OpenTrackOut() {
    if (sock_ >= 0) closesocket(static_cast<SOCKET>(sock_));
}

void OpenTrackOut::load(const std::filesystem::path& file) {
    std::lock_guard lock(mu_);
    file_ = file;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "enabled") enabled_ = (v == "1");
        else if (k == "port") { int p = std::atoi(v.c_str()); if (p >= 1 && p <= 65535) port_ = p; }
    }
}

void OpenTrackOut::save() {
    if (file_.empty()) return;
    std::ofstream out(file_, std::ios::trunc);
    if (out) out << "enabled=" << (enabled_ ? 1 : 0) << "\nport=" << port_ << "\n";
}

void OpenTrackOut::configure(bool enabled, int port) {
    std::lock_guard lock(mu_);
    enabled_ = enabled; port_ = (port >= 1 && port <= 65535) ? port : 4242; error_.clear();
    save();
}

bool OpenTrackOut::ensureSocket() {
    if (sock_ >= 0) return true;
    SOCKET s = openSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { error_ = "could not open a UDP socket"; return false; }
    sock_ = static_cast<int64_t>(s);
    return true;
}

void OpenTrackOut::onPose(bool valid, float yaw, float pitch, float roll) {
    std::lock_guard lock(mu_);
    // Never forward what OpenTrack would refuse (it drops a whole batch with a NaN or infinity) or what a damaged message could carry.
    if (!std::isfinite(yaw) || !std::isfinite(pitch) || !std::isfinite(roll) || std::fabs(yaw) > 360.f || std::fabs(pitch) > 360.f || std::fabs(roll) > 360.f) return;
    ++received_; lastRx_ = std::chrono::steady_clock::now();
    if (!enabled_ || !valid) return;
    if (!ensureSocket()) return;
    uint8_t d[48]; encodeOpenTrack(yaw, pitch, roll, d);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(static_cast<uint16_t>(port_)); inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    int n = sendto(static_cast<SOCKET>(sock_), reinterpret_cast<const char*>(d), 48, 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
    if (n == 48) { ++sent_; error_.clear(); } else error_ = "sending to OpenTrack failed";
}

HeadTrackStatus OpenTrackOut::status() {
    std::lock_guard lock(mu_);
    HeadTrackStatus s; s.enabled = enabled_; s.port = port_; s.received = received_; s.sent = sent_; s.error = error_;
    if (received_) s.lastRxAgeMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - lastRx_).count();
    return s;
}

} // namespace vs

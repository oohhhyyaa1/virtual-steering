#pragma once
// Limits how fast screenshot chunks leave the PC, so a transfer can never crowd out controller input.
// Session::outgoing used to send 4 chunks after EVERY input packet (about 480 KB/s at 120 packets/s) whatever the link:
// far more than Bluetooth carries, and a burst of datagrams after each input packet on Wi-Fi.
#include <algorithm>

namespace vs {

class ChunkPacer {
public:
    // Chunks per second each transport may use for a screenshot (1000-byte chunks). Input packets are ~120/s and tiny;
    // these leave the rest of the link free.
    static constexpr double kWifi = 350, kUsb = 1500, kBluetooth = 100;

    explicit ChunkPacer(double chunksPerSec = kWifi) : rate_(chunksPerSec) {}
    void setRate(double r) { rate_ = r; }
    void reset() { tokens_ = 1; last_ = 0; started_ = false; }

    // How many chunks may be sent now. `nowSec` is any monotonic clock in seconds.
    int allow(double nowSec) {
        if (!started_) { started_ = true; last_ = nowSec; tokens_ = 1; }
        const double burst = std::max(4.0, rate_ / 60);   // about one 60 Hz frame's worth, at least 4
        tokens_ = std::min(burst, tokens_ + std::max(0.0, nowSec - last_) * rate_);
        last_ = nowSec;
        const int n = static_cast<int>(tokens_);
        tokens_ -= n;
        return n;
    }

private:
    double rate_, tokens_ = 1, last_ = 0;
    bool started_ = false;
};

} // namespace vs

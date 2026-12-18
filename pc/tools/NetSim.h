#pragma once
// Deterministic network simulator for tests and fake_phone: loss (including bursts), delay with jitter, reordering and
// duplication. It never sleeps and never reads a clock: the caller passes the time, so a test can replay minutes of bad
// network in milliseconds, and the same seed always gives the same behaviour on every platform (only the raw
// std::mt19937 output is used; std::*_distribution differ between standard libraries).
#include <cstdint>
#include <random>
#include <vector>

namespace vs::sim {

struct NetProfile {
    double loss = 0;            // chance a datagram is lost while the link is "good" (0..1)
    double burstEnter = 0;      // chance per datagram that the link goes into a burst of loss (Gilbert-Elliott model)
    double burstExit = 0.3;     // chance per datagram that the burst ends
    double burstLoss = 0.9;     // loss chance inside a burst
    double delayMs = 0;         // base one-way delay
    double jitterMs = 0;        // extra delay, uniform 0..jitterMs (this is what reorders packets)
    double reorder = 0;         // chance a datagram is held back by an extra 3x jitter (or 30 ms) so later ones overtake it
    double duplicate = 0;       // chance a datagram arrives twice
    uint32_t seed = 1;
};

struct Delivery { double atMs; std::vector<uint8_t> data; };

class NetSim {
public:
    explicit NetSim(NetProfile p) : p_(p), rng_(p.seed) {}

    // A datagram enters the network at `nowMs`. Returns when (and how often) it will come out: empty if it was lost.
    std::vector<Delivery> offer(double nowMs, const std::vector<uint8_t>& data) {
        ++sent_;
        // Loss: the link flips into a bad state now and then; inside it most datagrams die.
        if (inBurst_) { if (uni() < p_.burstExit) inBurst_ = false; }
        else if (uni() < p_.burstEnter) inBurst_ = true;
        if (uni() < (inBurst_ ? p_.burstLoss : p_.loss)) { ++lost_; return {}; }
        std::vector<Delivery> out;
        auto one = [&] {
            double d = p_.delayMs + uni() * p_.jitterMs;
            if (uni() < p_.reorder) { d += p_.jitterMs > 0 ? 3 * p_.jitterMs : 30.0; ++reordered_; }
            out.push_back({nowMs + d, data});
        };
        one();
        if (uni() < p_.duplicate) { one(); ++duplicated_; }
        return out;
    }

    uint64_t sent() const { return sent_; }
    uint64_t lost() const { return lost_; }
    uint64_t reordered() const { return reordered_; }
    uint64_t duplicated() const { return duplicated_; }

private:
    double uni() { return (rng_() >> 8) / 16777216.0; }   // 24 random bits: [0,1)
    NetProfile p_;
    std::mt19937 rng_;
    bool inBurst_ = false;
    uint64_t sent_ = 0, lost_ = 0, reordered_ = 0, duplicated_ = 0;
};

} // namespace vs::sim

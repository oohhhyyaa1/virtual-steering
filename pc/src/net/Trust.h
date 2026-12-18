#pragma once
// Phone pairing (SPEC-v2.md §2.10). The PC shows a one-time pairing code; typing it on the phone gives both ends the
// same 128-bit secret without it ever crossing the network. Trusted phones are remembered in a file in the config folder.
#include "net/Crypto.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace vs {

constexpr size_t kKeyIdLen = 4, kSecretLen = 16, kNonceLen = 16, kMacLen = 8;

struct TrustedDevice {
    uint8_t id[kKeyIdLen] = {};
    uint8_t secret[kSecretLen] = {};
    std::string name;
};

// Session key for one connection: fresh nonces from both sides mean a recording of an earlier session is useless.
crypto::Digest sessionKey(const uint8_t secret[kSecretLen], const uint8_t phoneNonce[kNonceLen], const uint8_t pcNonce[kNonceLen]);
// First kMacLen bytes of HMAC(sessionKey, "vs-input-1" || packet).
void inputMac(const crypto::Digest& key, const uint8_t* packet, size_t len, uint8_t out[kMacLen]);

class TrustStore {
public:
    explicit TrustStore(std::filesystem::path file) : file_(std::move(file)) { load(); }

    // Starts pairing and returns the code to type on the phone (32 letters/digits in groups of four). Replaces any
    // earlier unused code. Valid for kPairingWindow. Empty string if the OS cannot give random numbers.
    std::string beginPairing();
    void cancelPairing();
    bool pairingActive();
    std::string pairingCode();   // the code shown now, or empty

    // Finds the secret for a key id: a trusted phone, or the pending one while its code is still valid.
    bool lookup(const uint8_t id[kKeyIdLen], uint8_t secretOut[kSecretLen]);
    // The phone proved it knows the secret. A pending code becomes a trusted phone. True if it was new.
    bool confirm(const uint8_t id[kKeyIdLen], const std::string& deviceName);
    void remove(const uint8_t id[kKeyIdLen]);
    std::vector<TrustedDevice> devices();

    // When on, Wi-Fi input must be signed by a paired phone. Off by default so older phones keep working.
    bool requirePairing() const { return require_; }
    void setRequirePairing(bool on);

    static constexpr auto kPairingWindow = std::chrono::minutes(10);

private:
    void load();
    void saveLocked();
    bool pendingValid() const;
    std::filesystem::path file_;
    std::mutex mu_;
    std::vector<TrustedDevice> trusted_;
    TrustedDevice pending_;
    bool havePending_ = false;
    std::chrono::steady_clock::time_point pendingAt_{};
    std::string pendingCode_;
    std::atomic<bool> require_{false};
};

} // namespace vs

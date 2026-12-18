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

constexpr size_t kKeyIdLen = 4, kSecretLen = 16, kNonceLen = 16, kMacLen = 8, kPairSaltLen = 8;
constexpr uint32_t kPairIterations = 100000;   // PBKDF2 cost of turning the 6-digit code into the key (both ends pay it once)
constexpr int kMaxPairFailures = 5;            // wrong signed packets for the pending code before it is cancelled
// The key a 6-digit code and a salt give: key id = first 4 bytes of the salt, secret = first 16 bytes of PBKDF2(code, salt).
void deriveFromCode(const std::string& code, const uint8_t salt[kPairSaltLen], uint8_t id[kKeyIdLen], uint8_t secret[kSecretLen], uint32_t iterations = kPairIterations);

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

    // Starts pairing and returns the 6-digit code to type on the phone. A random salt makes the key different every time, and
    // the code is stretched with PBKDF2 (about 0.1-0.5 s here). Replaces any earlier unused code. Valid for kPairingWindow, and
    // cancelled after kMaxPairFailures wrong guesses. Empty string if the OS cannot give random numbers.
    std::string beginPairing();
    void cancelPairing();
    bool pairingActive();
    std::string pairingCode();   // the code shown now, or empty

    // Finds the secret for a key id: a trusted phone, or the pending one while its code is still valid.
    bool lookup(const uint8_t id[kKeyIdLen], uint8_t secretOut[kSecretLen], bool* isPending = nullptr);
    // The public salt of the pending pairing (sent to a phone that asks, so it can derive the key from the code it was given).
    bool pendingSalt(uint8_t saltOut[kPairSaltLen]);
    // A signed packet for the pending key failed: too many and the code is cancelled.
    void noteFailure();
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
    uint8_t pendingSalt_[kPairSaltLen] = {};
    int failures_ = 0;
    std::atomic<bool> require_{false};
};

} // namespace vs

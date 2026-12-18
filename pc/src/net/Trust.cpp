#include "net/Trust.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace vs {

crypto::Digest sessionKey(const uint8_t secret[kSecretLen], const uint8_t phoneNonce[kNonceLen], const uint8_t pcNonce[kNonceLen]) {
    static const char label[] = "vs-session-1";
    uint8_t msg[sizeof label - 1 + 2 * kNonceLen];
    std::memcpy(msg, label, sizeof label - 1);
    std::memcpy(msg + sizeof label - 1, phoneNonce, kNonceLen);
    std::memcpy(msg + sizeof label - 1 + kNonceLen, pcNonce, kNonceLen);
    return crypto::hmacSha256(secret, kSecretLen, msg, sizeof msg);
}

void inputMac(const crypto::Digest& key, const uint8_t* packet, size_t len, uint8_t out[kMacLen]) {
    static const char label[] = "vs-input-1";
    std::vector<uint8_t> msg(label, label + sizeof label - 1);
    msg.insert(msg.end(), packet, packet + len);
    crypto::Digest d = crypto::hmacSha256(key.data(), key.size(), msg.data(), msg.size());
    std::memcpy(out, d.data(), kMacLen);
}

namespace {

std::string hex(const uint8_t* d, size_t n) {
    static const char* H = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += H[d[i] >> 4]; s += H[d[i] & 15]; }
    return s;
}
bool unhex(const std::string& s, uint8_t* out, size_t n) {
    if (s.size() != n * 2) return false;
    for (size_t i = 0; i < n; ++i) {
        unsigned v;
        if (std::sscanf(s.c_str() + i * 2, "%2x", &v) != 1) return false;
        out[i] = static_cast<uint8_t>(v);
    }
    return true;
}
std::string group(const std::string& s) {
    std::string g;
    for (size_t i = 0; i < s.size(); ++i) { if (i && i % 4 == 0) g += '-'; g += s[i]; }
    return g;
}

} // namespace

void TrustStore::load() {
    std::lock_guard lock(mu_);
    std::ifstream in(file_);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "require=1") { require_ = true; continue; }
        std::istringstream ls(line);
        std::string tag, id, sec;
        if (!(ls >> tag >> id >> sec) || tag != "dev") continue;   // unknown lines are skipped, not fatal
        TrustedDevice d;
        if (!unhex(id, d.id, kKeyIdLen) || !unhex(sec, d.secret, kSecretLen)) continue;
        std::getline(ls >> std::ws, d.name);
        trusted_.push_back(d);
    }
}

void TrustStore::saveLocked() {
    // Write beside the target, then replace it, so a crash never leaves a half-written trust file.
    std::filesystem::path tmp = file_;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << "require=" << (require_ ? 1 : 0) << "\n";
        for (auto& d : trusted_) out << "dev " << hex(d.id, kKeyIdLen) << " " << hex(d.secret, kSecretLen) << " " << d.name << "\n";
        if (!out) return;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file_, ec);
    if (ec) { std::filesystem::remove(file_, ec); std::filesystem::rename(tmp, file_, ec); }
}

bool TrustStore::pendingValid() const {
    return havePending_ && std::chrono::steady_clock::now() - pendingAt_ < kPairingWindow;
}

void deriveFromCode(const std::string& code, const uint8_t salt[kPairSaltLen], uint8_t id[kKeyIdLen], uint8_t secret[kSecretLen], uint32_t iterations) {
    uint8_t key[32];
    crypto::pbkdf2Sha256(reinterpret_cast<const uint8_t*>(code.data()), code.size(), salt, kPairSaltLen, iterations, key);
    std::memcpy(id, salt, kKeyIdLen);
    std::memcpy(secret, key, kSecretLen);
}

std::string TrustStore::beginPairing() {
    // Six uniformly random digits (reject bytes >= 250 so every digit is equally likely) and a random salt.
    std::string code;
    while (code.size() < 6) {
        uint8_t b;
        if (!crypto::randomBytes(&b, 1)) return {};
        if (b < 250) code += static_cast<char>('0' + b % 10);
    }
    uint8_t salt[kPairSaltLen];
    if (!crypto::randomBytes(salt, sizeof salt)) return {};
    TrustedDevice d;
    deriveFromCode(code, salt, d.id, d.secret);          // the slow part: done before taking the lock
    std::lock_guard lock(mu_);
    pending_ = d;
    std::memcpy(pendingSalt_, salt, kPairSaltLen);
    pendingCode_ = code;
    pendingAt_ = std::chrono::steady_clock::now();
    failures_ = 0;
    havePending_ = true;
    return pendingCode_;
}

bool TrustStore::pendingSalt(uint8_t saltOut[kPairSaltLen]) {
    std::lock_guard lock(mu_);
    if (!pendingValid()) return false;
    std::memcpy(saltOut, pendingSalt_, kPairSaltLen);
    return true;
}

void TrustStore::noteFailure() {
    std::lock_guard lock(mu_);
    if (havePending_ && ++failures_ >= kMaxPairFailures) { havePending_ = false; pendingCode_.clear(); }
}

void TrustStore::cancelPairing() { std::lock_guard lock(mu_); havePending_ = false; pendingCode_.clear(); }
bool TrustStore::pairingActive() { std::lock_guard lock(mu_); return pendingValid(); }
std::string TrustStore::pairingCode() { std::lock_guard lock(mu_); return pendingValid() ? pendingCode_ : std::string(); }

bool TrustStore::lookup(const uint8_t id[kKeyIdLen], uint8_t secretOut[kSecretLen], bool* isPending) {
    if (isPending) *isPending = false;
    std::lock_guard lock(mu_);
    for (auto& d : trusted_)
        if (crypto::equalConstantTime(d.id, id, kKeyIdLen)) { std::memcpy(secretOut, d.secret, kSecretLen); return true; }
    if (pendingValid() && crypto::equalConstantTime(pending_.id, id, kKeyIdLen)) {
        std::memcpy(secretOut, pending_.secret, kSecretLen);
        if (isPending) *isPending = true;
        return true;
    }
    return false;
}

bool TrustStore::confirm(const uint8_t id[kKeyIdLen], const std::string& deviceName) {
    std::lock_guard lock(mu_);
    if (!pendingValid() || !crypto::equalConstantTime(pending_.id, id, kKeyIdLen)) return false;
    TrustedDevice d = pending_;
    d.name = deviceName.substr(0, 60);
    for (char& c : d.name) if (c == '\n' || c == '\r') c = ' ';
    if (d.name.empty()) d.name = "Phone";
    trusted_.push_back(d);
    havePending_ = false;
    pendingCode_.clear();
    saveLocked();
    return true;
}

void TrustStore::remove(const uint8_t id[kKeyIdLen]) {
    std::lock_guard lock(mu_);
    for (auto it = trusted_.begin(); it != trusted_.end(); ++it)
        if (crypto::equalConstantTime(it->id, id, kKeyIdLen)) { trusted_.erase(it); break; }
    saveLocked();
}

std::vector<TrustedDevice> TrustStore::devices() { std::lock_guard lock(mu_); return trusted_; }

void TrustStore::setRequirePairing(bool on) { std::lock_guard lock(mu_); require_ = on; saveLocked(); }

} // namespace vs

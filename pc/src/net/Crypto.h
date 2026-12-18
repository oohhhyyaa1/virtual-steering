#pragma once
// Small, dependency-free primitives for phone pairing: SHA-256 (FIPS 180-4), HMAC-SHA256 (RFC 2104), a constant-time
// comparison, OS random bytes and Base32. Checked against the NIST / RFC 4231 test vectors in protocol_test.
// No algorithm of our own: this is only a portable implementation of the standard ones.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vs::crypto {

using Digest = std::array<uint8_t, 32>;

Digest sha256(const uint8_t* data, size_t len);
Digest hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* data, size_t len);
// True when both buffers are equal. Takes the same time wherever they differ.
bool equalConstantTime(const uint8_t* a, const uint8_t* b, size_t n);
// PBKDF2-HMAC-SHA256 (RFC 8018), one 32-byte block. Turns a short pairing code into a key at a deliberately slow, tunable cost.
void pbkdf2Sha256(const uint8_t* password, size_t passwordLen, const uint8_t* salt, size_t saltLen, uint32_t iterations, uint8_t out[32]);
// Cryptographically secure random bytes from the OS (BCryptGenRandom / getrandom). False on failure.
bool randomBytes(uint8_t* out, size_t n);

// RFC 4648 Base32 without padding, upper case. decode ignores spaces and dashes and is case-insensitive.
std::string base32Encode(const uint8_t* d, size_t n);
bool base32Decode(const std::string& s, std::vector<uint8_t>& out);

} // namespace vs::crypto

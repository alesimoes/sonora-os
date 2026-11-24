// SPDX-License-Identifier: GPL-3.0-or-later
//
// SHA-256 (a package against its manifest) and SHA-512 (inside Ed25519),
// FIPS 180-4, written here so the check needs no crypto library (OpenSSL
// leaves the app with #1183; ADR-0344 open question 1). Streaming, so a
// package is hashed without being held in memory.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::update {

class Sha256 {
public:
    Sha256();
    void update(const void* data, std::size_t size);
    std::array<uint8_t, 32> finish();

private:
    void block(const uint8_t* p);
    std::array<uint32_t, 8> h_;
    std::array<uint8_t, 64> buf_{};
    std::size_t used_ = 0;
    uint64_t total_ = 0;
};

class Sha512 {
public:
    Sha512();
    void update(const void* data, std::size_t size);
    std::array<uint8_t, 64> finish();

private:
    void block(const uint8_t* p);
    std::array<uint64_t, 8> h_;
    std::array<uint8_t, 128> buf_{};
    std::size_t used_ = 0;
    uint64_t total_ = 0;   // bytes; a package never nears 2^61
};

// Lower-case hex, the manifest's form.
std::string to_hex(const uint8_t* data, std::size_t size);
// False on an odd length or a non-hex digit; `out` holds the bytes.
bool from_hex(std::string_view hex, std::string& out);
std::string sha256_hex(std::string_view data);

}  // namespace sonora::update

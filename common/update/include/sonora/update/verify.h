// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trust (ADR-0344 section 2): the manifest is read only after its detached
// signature has passed over its exact bytes, and a package is used only
// after its size and SHA-256 match the manifest's. The algorithm is
// Ed25519 with up to two public keys built in (current and next, for
// rotation); the library behind SignatureVerifier is slice D's choice
// (ADR-0344 open question 1), so nothing here names one.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::update {

inline constexpr std::size_t kPublicKeyBytes = 32;
inline constexpr std::size_t kSignatureBytes = 64;
using PublicKey = std::array<uint8_t, kPublicKeyBytes>;

class SignatureVerifier {
public:
    virtual ~SignatureVerifier() = default;
    // True only when `signature` is a valid signature of `message` by one of
    // the built-in keys. In constant time over the signature.
    virtual bool verify(std::string_view message, std::string_view signature) const = 0;
};

// SHA-256 of a file, streamed, for a package too big to hold in memory.
class FileHasher {
public:
    virtual ~FileHasher() = default;
    // 64 lower-case hex digits, or empty with `why` when the file could not
    // be read.
    virtual std::string sha256_hex(const std::string& path, std::string& why) const = 0;
};

}  // namespace sonora::update

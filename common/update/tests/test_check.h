// SPDX-License-Identifier: GPL-3.0-or-later
//
// The CHECK macro the update tests share, and hex helpers for the golden
// vectors.
#pragma once

#include <cstdio>
#include <cstring>
#include <string>

#include "sonora/update/sha2.h"
#include "sonora/update/verify.h"

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

inline std::string unhex(const char* hex) {
    std::string out;
    sonora::update::from_hex(hex, out);
    return out;
}

inline sonora::update::PublicKey key_of(const char* hex) {
    sonora::update::PublicKey k{};
    const std::string b = unhex(hex);
    if (b.size() == k.size()) std::memcpy(k.data(), b.data(), k.size());
    return k;
}

inline int finish(const char* name) {
    if (failures == 0) std::printf("%s: ok\n", name);
    return failures == 0 ? 0 : 1;
}

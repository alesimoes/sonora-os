// SPDX-License-Identifier: GPL-3.0-or-later
//
// The per-launch token Sonora puts in the server's environment (ADR-0337):
// only a client that presents it gets agent rights on the local socket.
// The token is never logged or echoed.
#pragma once

#include <cstddef>
#include <string_view>

namespace sonora::agent::policy {

// Constant time in the presented length, so timing does not reveal a
// prefix. An empty expected token never matches: no token, no rights.
inline bool token_matches(std::string_view expected, std::string_view presented) {
    if (expected.empty() || expected.size() != presented.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < expected.size(); ++i)
        diff |= static_cast<unsigned char>(expected[i] ^ presented[i]);
    return diff == 0;
}

}  // namespace sonora::agent::policy

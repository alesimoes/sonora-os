// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/phone/token.h"

namespace sonora::phone {

std::string make_token(const RandomSource& random) {
    uint8_t bytes[kTokenBytes] = {};
    if (!random || !random(bytes, kTokenBytes)) return {};
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(kTokenBytes * 2);
    for (uint8_t b : bytes) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 0x0f]);
    }
    return out;
}

bool is_token(const std::string& text) {
    return text.size() == kTokenBytes * 2 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

bool tokens_equal(const std::string& expected, const std::string& given) {
    unsigned diff = expected.size() == given.size() ? 0u : 1u;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const unsigned char g = i < given.size() ? static_cast<unsigned char>(given[i]) : 0;
        diff |= static_cast<unsigned char>(expected[i]) ^ g;
    }
    return diff == 0 && !expected.empty();
}

}  // namespace sonora::phone

// SPDX-License-Identifier: GPL-3.0-or-later
#include "learned_text.h"

#include <cmath>
#include <cstddef>
#include <cstdlib>

namespace sonora::native::learned_text {

namespace {
const char kLearnedTag[] = "match-learned 2 ";
constexpr long kLearnedLimit = 400000;        // +-400 dB, the engine's own clamp
constexpr long kLearnedMaxFrames = 100000000;  // months of signal: a sanity bound
}  // namespace

std::string write(const std::vector<double>& db, std::uint64_t frames) {
    std::string text = kLearnedTag + std::to_string(db.size()) + ' ' + std::to_string(frames);
    for (const double v : db) text += ' ' + std::to_string(std::lround(v * 1000.0));
    return text;
}

bool read(const std::string& text, std::uint32_t n, std::vector<double>& db, long& frames, std::string& error) {
    const std::size_t tag = sizeof(kLearnedTag) - 1;
    if (text.compare(0, tag, kLearnedTag) != 0) {
        error = "not a Match measurement";
        return false;
    }
    const char* at = text.c_str() + tag;
    char* end = nullptr;
    const long count = std::strtol(at, &end, 10);
    if (end == at || count != static_cast<long>(n)) {
        error = "the Match measurement is for another grid";
        return false;
    }
    at = end;
    frames = std::strtol(at, &end, 10);
    if (end == at || frames < 1 || frames > kLearnedMaxFrames) {
        error = "the Match measurement does not say how much signal it is from";
        return false;
    }
    db.clear();
    db.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        at = end;
        const long v = std::strtol(at, &end, 10);
        if (end == at || v < -kLearnedLimit || v > kLearnedLimit) {
            error = "the Match measurement is cut short or out of range";
            return false;
        }
        db.push_back(static_cast<double>(v) / 1000.0);
    }
    if (*end != '\0') {
        error = "the Match measurement has more values than its grid";
        return false;
    }
    return true;
}

}  // namespace sonora::native::learned_text

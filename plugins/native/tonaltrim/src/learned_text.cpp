// SPDX-License-Identifier: GPL-3.0-or-later
#include "learned_text.h"

#include <cmath>
#include <cstddef>
#include <cstdlib>

namespace sonora::native::learned_text {

namespace {

const char kLearnedTag[] = "match-learned 3 ";
const char kLearnedTagNoOutside[] = "match-learned 2 ";
constexpr long kLearnedLimit = 400000;         // +-400 dB, the engine's own clamp
constexpr long kLearnedMaxFrames = 100000000;  // months of signal: a sanity bound
constexpr long kMinPoints = 8;
constexpr double kOutsideUnit = 100000.0;
// kMatchMaxOutside in those units: under a 32-bit long's end.
constexpr long kOutsideLimit = static_cast<long>(tonaltrim::kMatchMaxOutside * kOutsideUnit);

bool next_long(const char*& at, long lo, long hi, long& v) {
    char* end = nullptr;
    v = std::strtol(at, &end, 10);
    if (end == at || v < lo || v > hi) return false;
    at = end;
    return true;
}

}  // namespace

std::string write(const Measurement& m) {
    std::string text = kLearnedTag + std::to_string(m.db.size()) + ' ' + std::to_string(m.frames);
    for (const double v : m.db) text += ' ' + std::to_string(std::lround(v * 1000.0));
    for (const double v : m.outside) text += ' ' + std::to_string(std::lround(v * kOutsideUnit));
    return text;
}

bool read(const std::string& text, Measurement& m, std::string& error) {
    const std::size_t tag = sizeof(kLearnedTag) - 1;
    const bool with_outside = text.compare(0, tag, kLearnedTag) == 0;
    if (!with_outside && text.compare(0, tag, kLearnedTagNoOutside) != 0) {
        error = "not a Match measurement";
        return false;
    }
    const char* at = text.c_str() + tag;
    long count = 0, frames = 0, v = 0;
    if (!next_long(at, kMinPoints, static_cast<long>(tonaltrim::kMatchMaxGridPoints), count)) {
        error = "the Match measurement has no usable number of points";
        return false;
    }
    if (!next_long(at, 1, kLearnedMaxFrames, frames)) {
        error = "the Match measurement does not say how much signal it is from";
        return false;
    }
    m = {};
    m.frames = static_cast<std::uint64_t>(frames);
    m.db.reserve(static_cast<std::size_t>(count));
    for (long i = 0; i < count; ++i) {
        if (!next_long(at, -kLearnedLimit, kLearnedLimit, v)) {
            error = "the Match measurement is cut short or out of range";
            return false;
        }
        m.db.push_back(static_cast<double>(v) / 1000.0);
    }
    for (double& zone : m.outside) {
        if (!with_outside) break;
        if (!next_long(at, 0, kOutsideLimit, v)) {
            error = "the Match measurement is cut short or out of range";
            return false;
        }
        zone = static_cast<double>(v) / kOutsideUnit;
    }
    if (*at != '\0') {
        error = "the Match measurement has more values than its grid";
        return false;
    }
    return true;
}

}  // namespace sonora::native::learned_text

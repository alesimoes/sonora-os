// SPDX-License-Identifier: GPL-3.0-or-later
//
// A strip's plug-in delay and the delay compensation the session aligns to,
// in frames and in milliseconds (ADR-0012 section 7.3). No Qt. Only what the
// state block publishes is said: a track's chain latency and the session's
// compensation; the delay line each path gets is the engine's, not guessed.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::ui {

struct StripPdc {
    std::string text;   // under the strip: "dly 192 · 4.0 ms"
    std::string note;   // the hover: the same in words, with the session's
};

// A negative `own` or `compensation` is "no engine data"; a rate of 0 leaves
// the milliseconds out rather than invent them.
StripPdc strip_pdc(int64_t own, int64_t compensation, uint32_t rate);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tremolo and auto-pan (ADR-0011 §6, N0, modulation family), one processor
// with two modes.
//
// Tremolo: the gain follows a unipolar LFO, g = 1 - depth (1 - u) / 2 with
// u in [-1, 1] the LFO, so the signal swings between unity and 1 - depth and
// depth 0 is bit-exact. The right channel's LFO is offset by the spread (100 %
// is half a cycle, so the channels sum to a constant gain on a symmetric
// shape).
//
// Auto-pan: the LFO moves a pan position p = depth u in [-1, 1] with the
// constant-power sin/cos law (Blumlein), gL = sqrt2 cos(pi (p + 1) / 4),
// gR = sqrt2 sin(pi (p + 1) / 4): unity at the centre, gL^2 + gR^2 = 2.
// Applied as a balance, each channel keeping its own signal.
//
// Shapes: sine, triangle, and a soft square tanh(4 sin) / tanh(4), smooth
// enough that the gain never steps. No latency: the signal path is a gain.
// Every parameter is smoothed.
//
// Tempo sync (appended, off by default): one LFO cycle lasts the chosen note
// value at the host's tempo, or at the Tempo parameter when the host gives
// none, as AS Echo does. The transport carries a tempo only, so the LFO's
// phase is free-running: it is in time, not locked to the bar.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_tremolo();
// The analytic response the editor draws: one period of the LFO (response.h, ADR-0272).
const ResponseModel* tremolo_response() noexcept;

namespace tremolo {
enum : std::uint32_t {
    kBypass = 0,
    kMode,
    kRate,
    kDepth,
    kShape,
    kSpread,
    kSync,
    kNote,
    kTempo,
    kParamCount,
};
}  // namespace tremolo

}  // namespace sonora::native

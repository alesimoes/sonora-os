// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stepped EQ (ADR-0408): a four-band equaliser of the American discrete
// class. Each band has seven stepped frequencies and +/-12 dB; the two outer
// bands are a shelf or a peak. What makes the class is the proportional Q: a
// bell is broad at a small gain and narrows as the gain rises. The law and
// the frequencies are ours, set from the class's public description, not
// measured on any unit (src/design.h).
//
// The two outer bands also have a Q switch: AUTO (the default) is the classic
// law, the other positions hold a fixed Q.
//
// Each band is a matched second-order design (common/dsp/biquad.h, Vicanek
// 2016) at the session rate, run as a trapezoidal SVF whose coefficients ramp
// over each control block. Linear: no distortion, no aliasing. Latency zero.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_stepped_eq();
// The analytic response the editor draws (response.h, ADR-0272).
const ResponseModel* stepped_eq_response() noexcept;

// Parameter indices, fixed by the table (append-only).
namespace stepped_eq {
enum : std::uint32_t {
    kBypass = 0,
    kLowFreq,
    kLowGain,
    kLowShape,
    kLowQ,
    kLowMidFreq,
    kLowMidGain,
    kHighMidFreq,
    kHighMidGain,
    kHighFreq,
    kHighGain,
    kHighShape,
    kHighQ,
    kOutput,
    kParamCount,
};
}  // namespace stepped_eq

}  // namespace sonora::native

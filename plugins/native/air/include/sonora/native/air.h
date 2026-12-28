// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Air (ADR-0410): a fixed-band equaliser with an ultra-high shelf.
//
//   input -> bell 10 Hz -> bell 40 -> bell 160 -> bell 650 -> shelf 2.5 kHz
//         -> air shelf (boost only, 2.5 to 40 kHz) -> output
//
// - The band frequencies and the ranges are those published for the class;
//   the bandwidths are ours. The five fixed bands go -4.5 to +15 dB.
// - "Classic" Q law: each band has one fixed, broad Q that does not change
//   with gain. "Manual" hands the Q to a knob, one for the low end (the four
//   bells) and one for the high end (the two shelves).
// - The bells are bilinear (at 650 Hz and below, cramping is far above the
//   band's reach); the shelves are src/air_shelf.h, which also designs a
//   corner at or above Nyquist, so 40 kHz keeps its shape at 44.1 kHz.
// - Linear: no nonlinearity, no oversampling, latency zero in every
//   configuration.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_air();
// The analytic response the editor draws (response.h, ADR-0272).
const ResponseModel* air_response() noexcept;

namespace air {
enum : std::uint32_t {
    kBypass = 0,
    kG10,
    kG40,
    kG160,
    kG650,
    kG2k5,
    kAir,
    kAirFreq,
    kLowLaw,
    kLowQ,
    kHighLaw,
    kHighQ,
    kOutput,
    kParamCount,
};
constexpr int kBells = 4;
constexpr int kBands = 6;  // the bells, the 2.5 kHz shelf, the air shelf
constexpr double kBandHz[kBells + 1] = {10.0, 40.0, 160.0, 650.0, 2500.0};
constexpr double kAirFreqs[] = {2500.0, 5000.0, 10000.0, 15000.0, 20000.0, 40000.0};
constexpr int kAirFreqCount = 6;
constexpr double kClassicQ[kBands] = {0.5, 0.6, 0.6, 0.6, 0.6, 0.5};
}  // namespace air

}  // namespace sonora::native

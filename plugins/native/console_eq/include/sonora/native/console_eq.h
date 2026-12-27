// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Console EQ (ADR-0405): a three-band console module with a transformer
// input, in the layout of the classic British module; the values and the
// voicing are ours and no unit is modelled or named (ADR-0011 §5).
//
//   input x drive -> iron core -> / drive -> 18 dB/oct high pass
//     -> low band -> mid bell -> high band -> polarity -> output
//
// - The core is common/dsp's OutputStage with its large core (5 Hz corner,
//   1.2 V s, 1.0 full scale = 100 V), the output divided by the drive so the
//   small-signal gain is unity at any drive: DRIVE sets distortion, not level.
//   It is not oversampled (the transformer suite measures the core's
//   aliasing), so latency is zero.
// - Frequencies are stepped selectors, as on the module. OFF (mid, low, high
//   pass) takes the section out of the path.
// - Every section is a matched second-order design (common/dsp/biquad.h,
//   Vicanek 2016) run as a trapezoidal SVF whose coefficients ramp over a
//   control block. A selector glides to its new position over 20 ms.
// - Q (owner, beyond the original hardware): on a bell it is the width, the
//   gain at the centre unchanged; on a shelf it is the shelf's resonance
//   (0.71 plain, above it a bump toward the corner and a dip on the other
//   side), the frequency staying the half-gain point; on the high pass it is
//   the second-order section's Q (1.0 is the Butterworth 18 dB/oct).
// - EQ IN off crossfades the high pass and the three bands out of the path;
//   the iron stays. BYPASS (the base class) takes the whole unit out.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_console_eq();
// The analytic response the editor draws (response.h, ADR-0272).
const ResponseModel* console_eq_response() noexcept;

namespace console_eq {
// Ids are append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kDrive,
    kHighFreq,
    kHighQ,
    kHighBell,
    kHighGain,
    kMidFreq,
    kMidGain,
    kMidQ,
    kLowQ,
    kLowBell,
    kLowFreq,
    kLowGain,
    kHpfFreq,
    kHpfQ,
    kEqIn,
    kPhase,
    kOutput,
    kParamCount,
};
// What each selector position stands for; position 0 of mid, low and the
// high pass is OFF (0 Hz here).
constexpr double kHighFreqs[] = {8000.0, 10000.0, 12000.0, 16000.0};
constexpr double kMidFreqs[] = {0.0, 360.0, 700.0, 1600.0, 3200.0, 4800.0, 7200.0};
constexpr double kLowFreqs[] = {0.0, 35.0, 60.0, 110.0, 220.0};
constexpr double kHpfFreqs[] = {0.0, 50.0, 80.0, 160.0, 300.0};
constexpr int kHighSteps = 4, kMidSteps = 7, kLowSteps = 5, kHpfSteps = 5;
}  // namespace console_eq

}  // namespace sonora::native

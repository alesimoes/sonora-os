// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Punch (ADR-0409): a digitally controlled analogue compressor of our own,
// after the behaviour class of the one in brain/research/
// 2026-12-27-reference-gear-per-plugin.md section 8: a very fast to slow
// attack, curves that change with the ratio, an optical-style ratio with a
// long release tail, an all-buttons position and two distortion modes. No
// unit is measured or copied; every number is ours (the ADR says which).
//
//   input -> input gain -> gain element -> colour -> output gain
//         -> mix with the dry input -> output
//   key (input or external) -> detector high-pass -> input gain -> level
//         -> link -> gain computer -> envelope -> gain element
//
// - Input: how hard the signal drives the fixed threshold of the ratio.
// - Attack, release: the 63 % times of the gain change in dB (dynamics.h).
//   In "10:1 opto" a memory stage adds a tail of up to 20 s after sustained
//   reduction (envelope.h). "All buttons" lags the attack by 0.3 ms,
//   releases in 0.6 of the knob and drives the colour stage harder.
// - Distortion: clean, even (mostly second harmonic) or odd (third).
// - Quality: eco runs at the session rate with no latency (the default);
//   standard and high run detector, gain and colour 4x and 8x oversampled,
//   with latency. Eco aliases with fast timing and with distortion on high
//   notes. Reconfigures, so not automatable.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_punch();
// The analytic static curve the editor draws (response.h, ADR-0272).
const ResponseModel* punch_response() noexcept;

namespace punch {
enum : std::uint32_t {
    kBypass = 0,
    kInput,
    kAttack,
    kRelease,
    kRatio,
    kOutput,
    kDistortion,
    kScHpf,
    kLink,
    kMix,
    kExternalSc,
    kQuality,
    kParamCount,
};
// Choices of kRatio.
enum : int { kRatio1 = 0, kRatio2, kRatio3, kRatio4, kRatio6, kRatio10Opto, kRatio20, kRatioLimit, kRatioAll, kRatioCount };
// Choices of kDistortion.
enum : int { kClean = 0, kEven, kOdd };
// Oversampling factor of each quality choice.
constexpr std::uint32_t kFactors[] = {1, 4, 8};
}  // namespace punch

}  // namespace sonora::native

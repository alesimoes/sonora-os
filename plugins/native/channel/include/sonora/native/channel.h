// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel (ADR-0406): a large-format console channel strip. Input trim and
// polarity, high and low pass, a four band equaliser, a compressor and a
// gate/expander, with the order of dynamics and equaliser and the place of the
// filters chosen on the unit.
//
// - Filters and bands are the matched second-order designs of
//   common/dsp/biquad.h (M. Vicanek, "Matched Second Order Digital Filters",
//   2016): no cramping, no oversampling, so no latency.
// - Compressor and gate are the log domain, feed-forward design of
//   D. Giannoulis, M. Massberg and J. D. Reiss (JAES 60(6), 2012), the gate
//   with separate open and close thresholds and hold (J. Reiss and A.
//   McPherson, *Audio Effects*, 2014, ch. 6). Both read one key and their
//   gains multiply.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_channel();
// The analytic response the editor draws (response.h, ADR-0272): filters and
// bands, from the same designs process() runs.
const ResponseModel* channel_response() noexcept;

namespace channel {

// Append-only (param.h).
enum : std::uint32_t {
    kBypass = 0,
    kInput,
    kPhase,
    kHpfFreq,
    kHpfQ,
    kLpfFreq,
    kLpfQ,
    kFilterPos,
    kOrder,
    kEqType,
    kEqIn,
    kHfGain,
    kHfFreq,
    kHfQ,
    kHfBell,
    kHmfGain,
    kHmfFreq,
    kHmfQ,
    kLmfGain,
    kLmfFreq,
    kLmfQ,
    kLfGain,
    kLfFreq,
    kLfQ,
    kLfBell,
    kCompIn,
    kCompRatio,
    kCompThreshold,
    kCompRelease,
    kCompFast,
    kCompSoft,
    kCompLinRelease,
    kCompMakeup,
    kCompMix,
    kLink,
    kGateIn,
    kGateThreshold,
    kGateRange,
    kGateRelease,
    kGateMode,
    kGateFast,
    kGateHold,
    kGateHysteresis,
    kExternalSc,
    kListen,
    kOutput,
    kParamCount,
};

// Choice values.
enum : int { kFiltersPath = 0, kFiltersEq, kFiltersKey };
enum : int { kDynThenEq = 0, kEqThenDyn };
enum : int { kEqTypeA = 0, kEqTypeB };
enum : int { kModeGate = 0, kModeExpand };

// The filters are off at the end of their travel: the high pass below this,
// the low pass above this.
constexpr float kHpfOffBelowHz = 20.0f;
constexpr float kLpfOffAboveHz = 16000.0f;

// Meter slots (UiHints).
constexpr std::uint32_t kMeterGr = 0, kMeterGateGr = 1, kMeterIn = 2, kMeterOut = 3;

}  // namespace channel
}  // namespace sonora::native

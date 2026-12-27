// SPDX-License-Identifier: GPL-3.0-or-later
//
// Parametric EQ: high-pass and low-pass at 6 to 48 dB/oct, a low and a high
// shelf, four bells, output gain (ADR-0011 §6, N0).
//
// Every band is a matched second-order design (common/dsp/biquad.h,
// Vicanek 2016) run as a trapezoidal SVF whose coefficients are ramped, so
// automation never zippers or blows up.
//
// Two modes, a reconfiguring parameter:
// - "analog matched": the bands run at twice the session rate
//   inside a linear-phase half-band oversampler. Every band is within
//   0.1 dB of its analog prototype from 20 Hz to 20 kHz at 44.1 and 48 kHz
//   (ADR-0011 §3.2). Latency: the oversampler's, reported exactly.
// - "zero latency" (default): the same designs at the session rate. No latency, but
//   no single second-order section can hold 0.1 dB for a wide bell above a
//   few kHz at 44.1 or 48 kHz (common/dsp/tests/test_filters.cpp); the
//   deviation is reported, not hidden.
//
// Every band can work on the whole stereo signal, on the mid or on the side
// (placement); the shelves and bells can change shape (type) and follow the
// level of their own region (dynamic: threshold, range, attack, release); and
// any band can be listened to alone (ADR-0396). At the defaults all of that is
// off and the output is the one the EQ had before it existed.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_eq();
const Descriptor& eq_descriptor();
// The analytic response the editor draws (response.h, ADR-0272).
const ResponseModel* eq_response() noexcept;

// Parameter indices, fixed by the table (append-only).
namespace eq {
enum : std::uint32_t {
    kBypass = 0,
    kMode,
    kOutput,
    kHpfOn,
    kHpfFreq,
    kHpfSlope,
    kLpfOn,
    kLpfFreq,
    kLpfSlope,
    kLowShelfOn,
    kLowShelfFreq,
    kLowShelfGain,
    kLowShelfQ,
    kHighShelfOn,
    kHighShelfFreq,
    kHighShelfGain,
    kHighShelfQ,
    kBell1On,  // then freq, gain, q; bells 2-4 follow at +4 each
    // ADR-0396, appended: seven more for each of the six bands with a gain,
    // then the placement and the listen of the two filters.
    kBandExt = kBell1On + 16,
    kHpfPlace = kBandExt + 6 * 7,
    kHpfListen,
    kLpfPlace,
    kLpfListen,
    kParamCount,
};
constexpr std::uint32_t bell(int b, int field) { return kBell1On + 4 * b + field; }
// The bands with a gain, in this order everywhere: low shelf, high shelf,
// bells 1 to 4.
constexpr int kGainBands = 6;
enum BandField : std::uint32_t {
    kBandType = 0,
    kBandPlace,
    kBandRange,
    kBandThreshold,
    kBandAttack,
    kBandRelease,
    kBandListen,
};
constexpr std::uint32_t band_ext(int gain_band, BandField field) {
    return kBandExt + 7 * static_cast<std::uint32_t>(gain_band) + field;
}
// The steps of the type and placement choices.
enum BandType : int { kTypeBell = 0, kTypeLowShelf, kTypeHighShelf, kTypeNotch };
enum Placement : int { kPlaceStereo = 0, kPlaceMid, kPlaceSide };
// Slope choices, in dB/oct.
constexpr int kSlopes[] = {6, 12, 18, 24, 36, 48};
}  // namespace eq

}  // namespace sonora::native

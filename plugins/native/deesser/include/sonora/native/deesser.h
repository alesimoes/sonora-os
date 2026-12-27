// SPDX-License-Identifier: GPL-3.0-or-later
//
// De-esser: a sibilance compressor (ADR-0011 §6, N0).
//
// Band mode cuts a bell filter (the cookbook peaking section, matched
// design: M. Vicanek, "Matched Second Order Digital Filters", 2016) at the
// sibilance frequency by the reduction the detector asks for. The detector
// is a band-pass of the same frequency and width; its output, a
// sine-calibrated RMS level (a sine at the centre reads its peak level),
// goes through the Giannoulis et al. gain computer (JAES 60(6), 2012) and
// the branching smoother, so attack and release measure as set.
//
// Why a bell and not a crossover. A Linkwitz-Riley split (JAES 24(1), 1976)
// with the high leg reduced sums to an all-pass when nothing is reduced,
// which turns the phase and reads as 3 to 5 samples of latency on the
// impulse (measured). Subtracting the high leg from the input instead
// leaves the reduction ineffective, since the leg leads in phase (measured:
// about 3 dB of an intended 20). The bell is the identity at zero
// reduction, with no latency, and cuts the full amount at its centre.
//
// Wide mode applies the same reduction to the whole signal, per sample,
// which is the older, cruder de-esser and what some singers want. The range
// caps the reduction. Listen outputs the detector's key.
//
// Relative detection (ADR-0390). The absolute threshold above follows the
// track's level: a quiet verse is untouched, a loud chorus is cut all the
// time. With `detect` relative the detector is the level above the crossover
// minus the level of the whole signal, in dB, both over one window
// (kRelativeWindowS), so a gain in front of the plug-in changes nothing; the
// gain computer runs on that difference against `sensitivity`. The principle
// is the published one of the split-band units of the late 1970s; filters and
// constants are ours. Under kRelativeFloorDb there is no voice to compare
// with, and no reduction.
//
// Shelf (`shape`). Sibilance reaches from about 4 to 12 kHz and a bell cuts
// only its middle, so the shelf cuts everything above the crossover: a matched
// high shelf, the identity at zero reduction and without latency by the same
// argument as the bell. Its corner, and the relative key's, sit at
// kCrossoverRatio of FREQUENCY so the cut is nearly whole from FREQUENCY up
// and under 1 dB an octave below it (at 10 dB: -7.8 dB at F, -10.2 dB at 1.5 F,
// -0.3 dB at F/2, by the design equations).
//
// The defaults are what the plug-in did before these existed (absolute, bell):
// a session stores only the values that were moved, so the port default is
// what an old session opens with. A new insert is given relative and shelf by
// the interface (ui/qt insert_start_values.h).
//
// Listen removed outputs the input minus the processed signal: what is taken.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_deesser();
// The analytic response the editor draws (response.h, ADR-0272).
const ResponseModel* deesser_response() noexcept;

namespace deesser {
enum : std::uint32_t {
    kBypass = 0,
    kMode,
    kFrequency,
    kQ,
    kThreshold,
    kRatio,
    kKnee,
    kRange,
    kAttack,
    kRelease,
    kLink,
    kOutput,
    kListen,
    kDetect,         // 0 absolute (threshold), 1 relative (sensitivity)
    kSensitivity,    // dB the band may sit under the whole signal
    kShape,          // band mode's cut: 0 bell, 1 high shelf
    kListenRemoved,
    kParamCount,
};
constexpr double kCrossoverRatio = 0.8;
constexpr double kShelfQ = 0.9;
// Long enough to bridge a low voice's glottal period, short enough that the
// detector is on an "s" within some 7 ms of a vowel 9 dB louder.
constexpr double kRelativeWindowS = 0.002;
constexpr double kRelativeFloorDb = -70.0;
}  // namespace deesser

}  // namespace sonora::native

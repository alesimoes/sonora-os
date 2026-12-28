// SPDX-License-Identifier: GPL-3.0-or-later
//
// The six speakers' coils (ADR-0417 section 9); figures, links and reading
// error in brain/research/2026-12-27-classic-heads-circuit-values.md.
//
// Only Re is the maker's. None of these six has a published impedance curve or
// Q, so the rest is assumed(): the rise is read off the curves of two other
// 12-inch guitar speakers as |Z| / Re, and the peak is our figure between what
// those curves and another maker's Thiele-Small sheet give. `published` holds
// that like speaker's rise at this speaker's Re, marked Assumed, not a curve
// of this speaker.
#include "cab_load.h"

namespace sonora::native::cab {

namespace {

// Re of the version whose nominal ohms cabinets::kSpeakers lists.
constexpr double kDcOhms[] = {12.9, 13.1, 12.9, 12.13, 11.8, 7.0};
static_assert(sizeof kDcOhms / sizeof kDcOhms[0] == cabinets::kSpeakerCount, "a speaker without a coil");

constexpr double kPeakPerDc = 10.0;  // like speakers: 5.5 to 20

// One fit for all six, per ohm of Re, to kRise with each speaker's resonance
// in parallel: worst point 1.6 %.
constexpr double kL1PerOhm = 74.0e-6, kL2PerOhm = 80.5e-6, kR2PerOhm = 0.716;

struct Rise {
    double hz, per_dc;
};
// Mean of the two curves; from 500 Hz, where the coil and not the resonance is
// what is read.
constexpr Rise kRise[] = {{500, 1.12}, {1000, 1.41}, {2000, 1.93}, {3000, 2.26}, {5000, 2.98}, {6000, 3.40}};
static_assert(sizeof kRise / sizeof kRise[0] <= kMaxImpedancePoints, "too many points");

}  // namespace

CoilModel coil(std::uint32_t speaker) noexcept {
    CoilModel c;
    if (speaker < 1 || speaker > cabinets::kSpeakerCount) return c;
    const double dc = kDcOhms[speaker - 1];
    c.dc_ohms = dsp::sourced(dc);
    c.peak_ohms = dsp::assumed(kPeakPerDc * dc);
    c.l1_h = dsp::assumed(kL1PerOhm * dc);
    c.l2_h = dsp::assumed(kL2PerOhm * dc);
    c.r2_ohms = dsp::assumed(kR2PerOhm * dc);
    std::uint32_t n = 0;
    for (const Rise& r : kRise) c.published[n++] = {r.hz, r.per_dc * dc, dsp::Origin::Assumed};
    return c;
}

}  // namespace sonora::native::cab

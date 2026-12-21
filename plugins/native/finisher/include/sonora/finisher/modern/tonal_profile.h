// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern tonal stage's design: what a role profile's `modern` block
// (profile_schema2.h) asks the stage to do, as filter sections (ADR-0356
// sections 11.1 and 11.2; plan finisher.role_rack S2b, C3, A.9).
//
// One fixed layout, so a role change moves each section into its
// counterpart and never reorders the bank (taste_layer.h):
//   slot 0        the high-pass `hpf_hz`, second-order Butterworth
//                 (12 dB/oct; the schema has no slope field, and every hand
//                 HPF the profiles were folded from was 12 dB/oct or gentler);
//   slots 1..12   the taste entries in file order. `bell` and `notch` are
//                 cookbook bells (a schema `notch` carries a gain and a Q: a
//                 deep narrow bell, not an infinite notch); the shelves are
//                 cookbook shelves. `recording` entries are on only when the
//                 caller asks for them (Learn, or a session saved with them).
// The rails of A.9 / 11.1 are applied again here, after the validator,
// because a rail that only a loader checks is a rail one bad file skips:
//   1. a boost centred under 60 Hz without an HPF at or below half its
//      frequency is dropped;
//   2. the boosts centred under 60 Hz are scaled to sum to at most
//      `low_boost_max_db`;
//   3. a boost centred inside a `cut` band is dropped, and across every
//      `cut` band the whole design is measured (its analog curve on a
//      log grid, edges included): where it rises above 0 dB, the boosts
//      that lift the band are scaled down together until it does not. A
//      wide shelf centred outside the band cannot raise the level inside it
//      (cut bands are corners, never gains). The whole design, not each
//      section alone: the HPF that removes the band is what makes a low
//      shelf above it legitimate.
// Control threads only (the processor's constructor): plain values out.
#pragma once

#include <array>
#include <cstddef>

#include "sonora/dsp/biquad.h"
#include "sonora/finisher/modern/profile_schema2.h"

namespace sonora::finisher::modern {

inline constexpr std::size_t kTonalSlots = 1 + kMaxTaste;

struct TonalSection {
    bool on = false;
    dsp::FilterSpec spec;
};

using TonalDesign = std::array<TonalSection, kTonalSlots>;

// What the rails changed, for the tests and the report.
struct TonalRails {
    double sub_boost_db = 0.0;  // the boosts centred under 60 Hz, after the rails
    int dropped = 0;            // boosts removed by rail 1 or 3
    bool scaled = false;        // rail 2 scaled the sub boosts
    bool cut_scaled = false;    // rail 3 scaled boosts that lifted a cut band
};

TonalDesign design_tonal(const ModernTonal& t, bool recording, TonalRails* rails = nullptr);

// The design's analog target, |H(j 2 pi f)| in dB: the curve the stage's
// measured response is held to (the matched sections approximate it without
// the bilinear cramp, dsp/biquad.h).
double target_db(const TonalDesign& d, double hz) noexcept;

// The design's highest analog level inside [lo_hz, hi_hz], edges included.
double max_db_in(const TonalDesign& d, double lo_hz, double hi_hz) noexcept;
inline constexpr double kCutToleranceDb = 0.01;

// No section on: the stage passes the signal untouched.
bool is_identity(const TonalDesign& d) noexcept;

}  // namespace sonora::finisher::modern

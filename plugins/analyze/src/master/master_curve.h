// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's target curves (ADR-0318 §2).
//
// The Sonora curve is our own, derived from ADR-0046's octave table: its ten
// knots (31.5 Hz to 16 kHz, flat to a gentle bass emphasis then falling about
// 4 dB per octave above 1 kHz, after Pestana, Reiss and Barbosa, AES 135,
// 2013, and Katz, "Mastering Audio", 3rd ed., 2015) are interpolated linearly
// in log frequency to the 27 third-octave centres, and anchored so the mean
// of 500 Hz to 2 kHz is 0. Octave and third-octave band powers of one
// spectrum differ by a constant, which the anchoring removes, so the octave
// knots can be read at third-octave centres unchanged.
//
// No dataset is committed or read: a reference curve is the spectrum of a
// file the operator names, measured and discarded (plan §1 step 3); its
// name is echoed, never identified. The curve is tuned from listening
// (planning/FINAL-ACCEPTANCE.md) as a data change here, never from another
// product's output.
#pragma once

#include <array>
#include <string>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master {

// ADR-0046's octave target, dB re the 1 kHz band (data/mastering_rules.json
// "target_db"; a test holds the two equal).
constexpr int kCurveKnots = 10;
constexpr std::array<double, kCurveKnots> kKnotHz = {31.5, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
constexpr std::array<double, kCurveKnots> kKnotDb = {-3.0, 4.0, 5.0, 3.0, 1.5, 0.0, -3.0, -6.5, -10.5, -16.0};

SpectralTarget sonora_curve();

// The shape of `reference` as a target. Bands its rate cannot hold fall back
// to the Sonora curve (re-anchored), so the result is always complete.
bool reference_curve(const StereoBuffer& reference, const std::string& name, SpectralTarget& out, std::string& error);

// `curve` raised below 125 Hz to what `low_end` asks of this mix, and the mix's
// deviations restated against it. Curve changes nothing.
void set_low_end(MasterLowEnd low_end, SpectralTarget& curve, MasterDiagnosis& mix);

}  // namespace sonora::analyze::master

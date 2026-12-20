// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared steps of the real Measurer and RoleProfiler (plan
// finisher.role_rack, A1): measure one signal, turn it into the report's
// common blocks, and write the band and tone differences between two.
#pragma once

#include <array>
#include <string>

#include "measure_signal.h"
#include "measure_spectrum.h"
#include "measure_stats.h"
#include "sonora/analyze/measure/measure_report.h"

namespace sonora::analyze::measure::detail {

struct Analysis {
    PreparedSignal signal;
    SignalStats stats;
    SpectrumStats spectrum;
};

bool analyze(const MeasureRequest& request, Analysis& out, std::string& error);

// level_db of the report: the band's power in dB minus the integrated LUFS.
std::array<double, kGridBands> levels_db(const Analysis& a);

// A kind = Measure report of one signal: loudness (no level re mix), stereo,
// the band levels with target = level and gain 0, cut_here applied.
void fill_measure(const Analysis& a, const std::string& source, MeasureReport& r);

// gain[i] (dB, before the limits) moves the band towards a target: clamped
// to +-60, never a boost in a cut_here band, target_db = level_db + gain.
// Call after fill_measure, which fixed which bands are cut_here.
void set_band_gains(MeasureReport& r, const std::array<double, kGridBands>& gain);

// The six broad bands' share of the 20 Hz - 16 kHz power, in dB, from the
// grid (a band belongs to the broad band holding its centre).
std::array<double, kToneBandCount> tone_shares_db(const SpectrumStats& s);

// Per-band difference of two signals at equal total power: other minus
// reference. When `target_is_delta` the target is that same difference (a
// role profile: what the finished did to the raw), else 0 (a compare: match
// the reference). A band is cut_here when the reference's broad band holds
// no energy; there neither delta nor target is a boost.
void set_tone(MeasureReport& r, const SpectrumStats& reference, const SpectrumStats& other,
              bool target_is_delta);

}  // namespace sonora::analyze::measure::detail

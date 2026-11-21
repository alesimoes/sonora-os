// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settings Mix Balance moves and what they do to a spectrum, in closed
// form, so the search can try thousands of them without rendering (the real
// `eq` and `multiband` render the candidate that is kept, and what they
// measure corrects the model: mb_searcher.h).
//
// - eq: the analog prototypes of the standard bell and shelf (R. Bristow-
//   Johnson, "Cookbook formulae for audio EQ biquad filter coefficients")
//   and a Butterworth high-pass. The native eq is a matched digital design of
//   the same prototypes (ADR-0011 §3.2); near Nyquist it departs from them,
//   which the real render then shows.
// - multiband: the static curve of the log-domain soft-knee gain computer
//   (Giannoulis, Massberg and Reiss, JAES 60(6), 2012), which is what the
//   native compressor implements, ignoring attack and release.
// Offline only; allocates.
#pragma once

#include <array>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/mix_balance_features.h"

namespace sonora::analyze::mixbalance {

struct Bell {
    double freq = 1000.0;
    double gain_db = 0.0;
    double q = 1.0;
};

struct EqSettings {
    std::array<Bell, 4> bells{};
    int n_bells = 0;  // bell1 .. bellN are in use
    bool low_shelf = false;
    double low_freq = 100.0, low_gain_db = 0.0;
    bool high_shelf = false;
    double high_freq = 10000.0, high_gain_db = 0.0;
    bool hpf = false;
    double hpf_freq = 40.0;
    double output_db = 0.0;

    bool any() const { return n_bells > 0 || low_shelf || high_shelf || hpf || output_db != 0.0; }
};

constexpr int kMaxBells = 4;

// Gain at `hz`, dB (output gain excluded: it is level, not shape).
double eq_response_db(const EqSettings& s, double hz);
// At the centre of each ERB band.
std::array<double, kMaskingBands> eq_gain_at_erb_db(const EqSettings& s);
// The most negative gain on a 20 Hz - 20 kHz log grid.
double eq_deepest_cut_db(const EqSettings& s);
// Values as the proposal states them: gains to 0.1 dB, frequencies to 1 Hz,
// Q to 0.01, so what is searched is what is shown and applied.
void round_eq(EqSettings& s);
ProposalStep eq_step(const EqSettings& s);

struct BandComp {
    double threshold_db = 0.0;  // on the band's detector level, dBFS
    double ratio = 1.0;         // 1 = off
};

struct MultibandSettings {
    std::array<BandComp, 4> band{};
    double attack_ms = 20.0;
    double release_ms = 200.0;
    bool any() const {
        for (const auto& b : band)
            if (b.ratio > 1.0) return true;
        return false;
    }
};

// The crossovers sit on the metric's own band edges (150 Hz, 1 kHz, 6 kHz),
// so multiband band i covers metric bands 2i and 2i + 1.
constexpr double kMultibandCrossoverHz[3] = {150.0, 1000.0, 6000.0};
constexpr double kMultibandKneeDb = 6.0;

// Gain reduction (positive dB) of the soft-knee computer for a level.
double comp_gain_reduction_db(double level_db, const BandComp& c);
void round_multiband(MultibandSettings& s);
ProposalStep multiband_step(const MultibandSettings& s);

}  // namespace sonora::analyze::mixbalance

// SPDX-License-Identifier: GPL-3.0-or-later
//
// From onsets to deviations (design 6.2 to 6.4, M8 and M9).
//
//  1. Coarse lag: the gross lag of the unit against the target, from the
//     correlation of the two onset envelopes, so a part that sits 30 ms
//     late as a whole pairs its notes with the right targets. Searched over
//     twice the span: a clearly stronger peak outside it refuses the unit;
//     among equal aliases inside, the smallest move wins, or, two about
//     equally far, the unit is ambiguous: lag 0, confidence halved.
//  2. Pairs: each strong onset with the nearest target in a window of
//     0.45 of the local target spacing, kept when mutual. A pair is
//     rejected for being ambiguous (a second candidate nearly as near),
//     never for being large: a note 40 ms late among tight ones is the
//     note to fix.
//  3. Statistics: the unit's bias, spread, typical deviation and matched
//     share; and the shift each note wants under the strength, tolerance
//     and keep-feel settings.
#pragma once

#include <cstdint>
#include <vector>

#include "synctracks/onsets.h"
#include "synctracks/tempo.h"

namespace sonora::analyze::synctracks {

struct Target {
    double at = 0.0;  // session frames, the onset detector's time base
    float strength = 1.0f;
    bool sub = false;  // live level 2: a kit hit at a subdivision, not a beat head (live_level2.h)
};

struct CoarseLag {
    double lag = 0.0;            // frames; positive: the unit is late
    double peak = 0.0;           // normalised correlation at the lag
    bool ambiguous = false;
    double conf_factor = 1.0;    // 6.2 rules 4 and 5: 0.75 nearest of equal aliases, 0.5 ambiguous
    bool beyond = false;         // the correlation peaks outside the span
    double beyond_lag = 0.0;     // where, frames
};

// Gaussian-kernel envelopes of strong onsets (sd 4 ms); lags searched over
// +-2 * max_lag so a part off by more than the span is named, not aliased.
CoarseLag coarse_lag(const std::vector<Onset>& unit, const std::vector<Target>& target, double rate, double max_lag);

// The largest normalised correlation of two units' strong onsets within
// +-span, with a 1 ms kernel: above 0.9 they look like the same source (8.6).
double onset_similarity(const std::vector<Onset>& a, const std::vector<Onset>& b, double rate, double span);

struct Match {
    std::size_t onset = 0;  // index into the unit's onsets
    double at = 0.0;        // the onset's peak
    double target = 0.0;
    double delta = 0.0;     // at - target: positive, the note is late
    double conf = 0.0;      // c_i
    double weight = 0.0;    // h_i * c_i / sigma_i^2
    bool head = false;      // the target is on a beat
    double want = 0.0;      // u_i: the shift this note wants, frames
    double full = 0.0;      // -e_i: the shift that would put it on its target, gated or not
    double sigma = 0.0;     // the onset's timing uncertainty, frames (6.4 gate)
    double window = 0.0;    // W_i: the half-width it was paired within, frames (6.3 rhythm test)
};

struct MatchSettings {
    double max_lag = 0.0;    // frames
    double rate = 48000.0;
    // v1 (design 6.8): the per-note scan half-width around each head,
    // frames; 0 falls back to max_lag.
    double scan = 0.0;
};

// Heads (strong targets) with no strong unit onset within +-scan once the
// whole-unit lag is removed: a neutral diagnostics count (design 6.8).
std::size_t heads_unscanned(const std::vector<Onset>& unit, const std::vector<Target>& target, double lag, double scan);

std::vector<Match> match_unit(const std::vector<Onset>& unit, const std::vector<Target>& target, const CoarseLag& lag,
                              const BeatGrid& grid, const MatchSettings& s);

struct ShiftSettings {
    double strength = 1.0;
    double tolerance = 0.0;  // frames
    bool keep_feel = false;
};

struct UnitStats {
    double bias = 0.0;    // weighted median delta, frames
    double spread = 0.0;  // 1.4826 * weighted MAD, frames
    double dev = 0.0;     // weighted RMS of delta - (keep_feel ? bias : 0)
    double share = 0.0;   // matched over the sparser side's strong onsets
    double rm = 0.0;      // R_m, the weighted resultant of the deltas on their windows (6.3)
    double n_eff = 0.0;   // (sum c)^2 / sum c^2
};

// Strong onsets that may be matched; `unit` holds the unit's own onsets
// (own_onsets, design 4.2c: no tail, no bleed).
std::size_t matchable_count(const std::vector<Onset>& unit, double rate);

// 6.3: does the unit follow the reference? R_m against its closed-form
// null, R_m >= min(0.8, max(0.35, sqrt(10 / n))).
void rhythm_test(const std::vector<Match>& m, double l0, UnitStats& st);
bool follows_reference(const UnitStats& st);

UnitStats unit_stats(const std::vector<Match>& m, std::size_t unit_strong, std::size_t target_strong, bool keep_feel);

// u_i for every match (6.4): the hard tolerance gate, then the strength.
void wanted_shifts(std::vector<Match>& m, const UnitStats& st, const ShiftSettings& s);

// Strong targets inside [from, to]: the reference's notes in the unit's span.
std::size_t strong_targets_in(const std::vector<Target>& t, double from, double to);

}  // namespace sonora::analyze::synctracks

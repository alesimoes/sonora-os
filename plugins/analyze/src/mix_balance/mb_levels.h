// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which faders to move, and by how much (ADR-0315, amendment 2026-12-27).
//
// The mix's long-term spectrum is the power sum of its tracks', so a gain x_u
// (dB) on every unit u predicts it: M_b + 10 log10(sum_u 10^(x_u/10) E_ub /
// sum_u E_ub), with M_b the measured mix and E_ub the unit's energy in band b.
// The moves are the ridge-regularised least squares fit of that prediction to
// the target's shape (mean removed: a target says nothing about loudness),
// found by damped Gauss-Newton inside the fader limit. The ridge keeps every
// fader where it is unless the spectrum gives a reason to move it, and shares
// a band two instruments fill between them instead of guessing.
//
// A unit is what an engineer moves together: the tracks of one role on one
// sub-bus (the kick's two microphones, the rhythm guitars). The lead is its
// own unit, and so is a track whose role is not known. The balance inside a
// unit is the operator's and is never touched.
//
// What it cannot hear: two instruments with the same spectrum, and an
// arrangement the reference does not have. Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "mb_manifest.h"
#include "sonora/analyze/mix_balance_level.h"
#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

constexpr double kLevelMinMoveDb = 1.5;     // a smaller move is not heard as a change of balance
constexpr double kLevelStepDb = 0.5;        // what is proposed is what a hand sets
constexpr double kLevelMinGainDb = 0.3;     // the fit must bring the mix this much closer (RMS), or nothing moves
constexpr double kLevelRidge = 0.01;        // per dB^2 of mean move, against (error / 2 dB)^2

struct LevelGoal {
    std::vector<double> band_db;  // the target's level per band, any offset
    bool erb = false;             // kMaskingBands ERB bands (a reference), else the eight mix bands
    double max_move_db = kLevelMaxDb;
    std::string against;          // "the reference", "the rock curve (provisional)"
};

// The reference's own spectrum in ERB bands: fine enough to tell a kick from
// a bass, which the eight mix bands are not.
bool level_goal_of_reference(const MonoBuffer& reference, LevelGoal& out, std::string& error);
LevelGoal level_goal_of_curve(const MixTarget& target);

// `tracks` at the gain they are heard at, in the manifest's order. Empty when
// nothing is worth moving.
std::vector<LevelMove> propose_levels(const Manifest& manifest, const std::vector<MixTrackInput>& tracks,
                                      const std::string& leader, const LevelGoal& goal);

// `tracks` with the moves on them, what the insert search then works on.
void apply_levels(const std::vector<LevelMove>& levels, std::vector<MixTrackInput>& tracks);

}  // namespace sonora::analyze::mixbalance

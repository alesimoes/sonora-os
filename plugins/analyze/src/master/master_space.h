// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chain the Master Assistant searches over (plan §1 step 4 and "Search
// space"): eq (corrective cuts, high-pass for sub-bass) -> multiband (gentle,
// only where a band's short-term level swings) -> imager (WidthLow toward
// mono, the others within +-15 %) -> the mastering console (broad tonal
// moves, glue compression at a fixed 2:1, saturator eco, gain, true-peak
// limiter at the destination's ceiling). All four are the native processors
// the Master can hold; every value is a plain parameter the operator sees.
//
// build_seed() is an analytic first guess from the diagnosis (the ADR-0046
// rule pass's job, redone at third-octave resolution): cuts where the mix is
// above the curve, boosts where it is below, mono bass when the low end is
// wide, compression only on a dynamic mix. The search then moves the bounded
// parameters (master_dims()) with CMA-ES. Parameters that are not searched
// (the compressor's ratio, the ceiling, auto-level, latency mode) are fixed
// in the seed: the limiter's ceiling IS the destination, and auto-level stays
// off so the chain is not a second, time-varying normaliser.
// Offline only; allocates.
#pragma once

#include <cstddef>
#include <vector>

#include "master_analyser.h"
#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master {

struct SeedInputs {
    MasterDiagnosis before;  // the whole mix, untreated
    ExtraMeasures extras;
    LoudnessTarget target;
};

// Console gain range and the EQ output that carries a larger move.
constexpr double kConsoleGainMaxDb = 12.0;
constexpr double kEqOutputMaxDb = 24.0;
constexpr int kMaxCuts = 4;

ChainProposal build_seed(const SeedInputs& in);

// The parameter of the console, the eq or the others by id in a step.
ProposalParam* find_param(ProposalStep& step, const char* id);
const ProposalParam* find_param(const ProposalStep& step, const char* id);
ProposalStep* find_step(ChainProposal& chain, const char* plugin);
const ProposalStep* find_step(const ChainProposal& chain, const char* plugin);

// One searched value: the step's parameter and its bounds (log: geometric).
struct MasterDim {
    std::size_t step = 0;
    std::size_t param = 0;
    double lo = 0.0;
    double hi = 1.0;
    bool log = false;
};

std::vector<MasterDim> master_dims(const ChainProposal& seed);
std::vector<double> encode_point(const std::vector<MasterDim>& dims, const ChainProposal& chain);
ChainProposal decode_point(const std::vector<MasterDim>& dims, const ChainProposal& seed,
                           const std::vector<double>& u);

// The chain without the steps that change nothing (a bell at 0 dB, a
// multiband at 1:1, an imager at 100 %): a step the operator would only have
// to delete. The mastering console stays: it carries the ceiling.
ChainProposal prune_neutral(const ChainProposal& chain);

// The chain with the console's low shelf held at 0 dB or above: what the search
// uses when the operator's low end is to be kept.
ChainProposal without_low_cut(const ChainProposal& chain);

// The same chain with the console's gain moved by `delta_db` (before the
// limiter), spilling into the eq's output past the console's own range.
ChainProposal with_gain_delta(const ChainProposal& chain, double delta_db);

}  // namespace sonora::analyze::master

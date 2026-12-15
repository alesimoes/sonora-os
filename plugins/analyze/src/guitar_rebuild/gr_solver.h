// SPDX-License-Identifier: GPL-3.0-or-later
//
// The solver (ADR-0379 §3, plan §5), an automatic closed loop against the real
// offline render, at the finest resolution the measure has (gr_fine.h):
//
//   repeat: 1. set the two send levels (damped Gauss-Newton, Levenberg 1944 /
//              Marquardt 1963, finite-difference Jacobian) so the coarse
//              meters, loudness, mud, harsh, resonance and low-mono sit in
//              tolerance with the EQ as it is;
//           2. render through the real plugins, measure the 1/96-octave curve,
//              take its difference from the target, and fit bells to what
//              remains greedily from the largest deviation, chained over AS EQ
//              inserts (four bells each);
//           3. render again and judge every criterion;
//   until all are met, the bell budget is spent, or the rounds are used.
// The best round (fewest misses, then smallest residual) is kept.
//
// Layers: Gtr Body (band-pass 110-1000 Hz -> AS Saturator) and Gtr Presence
// (band-pass 1.6-5.2 kHz, notch at the largest 2.5-4.5 kHz resonance, default
// 3.3 kHz -3 dB Q 2 -> AS Saturator -> AS Imager, width from the target's side
// figures, at most 130 %, only when the guitar has a side). Boosts are what the
// layers are for; the EQ carries the rest.
// Offline only; allocates.
#pragma once

#include <atomic>
#include <string>

#include "gr_audio.h"
#include "gr_criteria.h"
#include "gr_fine.h"
#include "gr_metrics.h"
#include "sonora/api/guitar_rebuild.h"

namespace sonora::analyze::guitar_rebuild {

struct SolveOptions {
    int iterations = 3;               // Gauss-Newton steps on the sends per round
    int rounds = 5;                   // closed-loop rounds
    std::size_t max_bells = kFineMaxBells;
    // The user's match tolerance (plugin setting, default 1.5 dB): every band
    // within it, fizz no more than it over the target. The contract field comes
    // with ADR-0379 §5; this is the seam.
    double tolerance_db = kBandTolDb;
    const std::atomic<bool>* cancel = nullptr;
};

struct FineReport {
    FineCurve reference, current, target, rendered;  // per fine band
    FineEq eq;                        // every bell (the contract holds fewer), the measured residual and its stats
    int rounds_run = 0;
    int renders = 0;
};

struct SolveResult {
    api::RebuildProposal proposal;    // contract form: at most kMaxRebuildEqBands bells, the largest
    CriteriaResult criteria;          // of the full chain's render
    FineReport fine;
};

// `proposal.notes` already in `result` are kept. False with `error` for a
// render that failed; `cancelled` when the flag was raised.
bool solve_rebuild(const StereoBuffer& guitar, const SignalMeasure& current, const FineCurve& current_fine,
                   const api::RebuildMeasure& target, const FineCurve& target_fine, const FineCurve& reference_fine,
                   const SolveOptions& opt, SolveResult& result, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild

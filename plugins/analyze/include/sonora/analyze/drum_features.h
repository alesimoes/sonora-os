// SPDX-License-Identifier: GPL-3.0-or-later
//
// Kick and snare tolerances and the per-case gates (ADR-0325 §1, method
// ADR-0326 §3). The families are registered in tone_features.h; this file
// says how close is close enough, per class and per case:
//
//   Mix (M)       Approximate: the native-chain table of the drums plan
//                 (planning/plans/ai.tone_match_drums.md §1), unchanged.
//   Isolated (S)  Matched: plan ai.tone_match_drums_neural §1.2 row S.
//   Capture (C)   Exact capture: S tightened on spectrum, attack and decay,
//                 plus ESR <= 0.03 on the held-out hits.
//
// Body f0 is gated only in S and C *with Voice*: processing cannot move a
// drum's tuning, so without Voice the f0 row is a residual the window
// reports, never a pass or a fail (the honesty rule of ADR-0326 §3).
// Offline only; allocates.
#pragma once

#include <string>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/tonematch/card_tonematch.h"

namespace sonora::analyze {

// The families a drum class measures, in registry order.
inline std::vector<std::string> drum_families(InstrumentClass c) {
    if (c == InstrumentClass::Snare)
        return {"attack", "body", "click_wires", "ring", "decay", "hit_spectrum", "saturation"};
    return {"attack", "body", "sub", "click_wires", "decay", "hit_spectrum", "saturation"};
}

// Mode M (and the CMA-ES chain's) table. Body f0 is absent: residual only.
inline ToneTolerances drum_tolerances(InstrumentClass c) {
    using M = FeatureMetric;
    ToneTolerances t = {
        {"attack", "rise_ms", M::Abs, 1.0},
        {"attack", "prominence_db", M::Abs, 1.5},
        {"body", "level_db", M::Abs, 2.0},
        {"click_wires", "level_db", M::Abs, 2.0},
        {"decay", "t20_ms", M::Relative, 0.15},
        {"hit_spectrum", "fine_db", M::RmsMeanRemoved, 1.5},
        {"saturation", "crest_db", M::Abs, 1.5},
        {"saturation", "h2_h3_db", M::MaxAbs, 3.0},
    };
    if (c == InstrumentClass::Kick) t.push_back({"sub", "level_db", M::Abs, 2.0});
    if (c == InstrumentClass::Snare) {
        t.push_back({"click_wires", "flatness", M::Abs, 0.05});
        t.push_back({"ring", "level_db", M::Abs, 3.0});
    }
    return t;
}

struct DrumGates {
    ToneTolerances gated;          // a miss drops the tier (ADR-0324 §4)
    ToneTolerances residual_only;  // reported with its value, never a pass
    bool has_esr = false;          // capture only: paired hits exist
    double esr = 0.0;
};

namespace drum_detail {

inline void set_tol(ToneTolerances& t, const char* family, const char* value, double tol) {
    for (auto& x : t)
        if (x.family == family && x.value == value) x.tolerance = tol;
}

}  // namespace drum_detail

// The gates a fit of class `c` must meet to claim mode `m`'s ceiling tier.
// `voice` says whether the Voice stage took part (ADR-0327 §3).
inline DrumGates drum_gates(InstrumentClass c, sonora::tonematch::Mode m, bool voice) {
    using sonora::tonematch::Mode;
    DrumGates g;
    g.gated = drum_tolerances(c);
    const FeatureTolerance f0{"body", "f0_hz", FeatureMetric::Relative, 0.03};
    if (m == Mode::Mix) {
        g.residual_only.push_back(f0);
        return g;
    }
    drum_detail::set_tol(g.gated, "hit_spectrum", "fine_db", 1.0);
    drum_detail::set_tol(g.gated, "attack", "rise_ms", 0.5);
    drum_detail::set_tol(g.gated, "attack", "prominence_db", 1.0);
    drum_detail::set_tol(g.gated, "body", "level_db", 1.5);
    drum_detail::set_tol(g.gated, "sub", "level_db", 1.5);
    drum_detail::set_tol(g.gated, "click_wires", "level_db", 1.5);
    drum_detail::set_tol(g.gated, "decay", "t20_ms", 0.10);
    drum_detail::set_tol(g.gated, "saturation", "crest_db", 1.0);
    drum_detail::set_tol(g.gated, "saturation", "h2_h3_db", 2.0);
    if (m == Mode::Capture) {
        drum_detail::set_tol(g.gated, "hit_spectrum", "fine_db", 0.5);
        drum_detail::set_tol(g.gated, "decay", "t20_ms", 0.05);
        g.has_esr = true;
        g.esr = 0.03;
    }
    (voice ? g.gated : g.residual_only).push_back(f0);
    return g;
}

}  // namespace sonora::analyze

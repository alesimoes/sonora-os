// SPDX-License-Identifier: GPL-3.0-or-later
//
// The progress of a neural fit as the window reads it (spec section 4): the
// four-phase stepper, the step count, the ETA the trainer gave, and the two
// score cards. The window holds no clock: the ETA is the trainer's `eta_s`,
// relayed by the analyzer, and nothing here reads the time.
//
// The trainer's progress lines carry `scores` (ADR-0323 section 5). The
// window reads three names from them when present: `baseline_score` and
// `neural_score` for the cards and `esr` for the paired-capture readout. A
// line without them leaves that part empty; it is never a made-up zero.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/tonematch_neural.h"
#include "sonora/ui_tone_match/neural_view.h"

namespace sonora::ui_tone_match {

constexpr const char* kScoreBaseline = "baseline_score";
constexpr const char* kScoreNeural = "neural_score";
constexpr const char* kScoreEsr = "esr";

Phase phase_of(analyze::FitPhase p) noexcept;
const char* phase_key(Phase p) noexcept;
std::string phase_label(Phase p);  // "Warm start"
std::string phase_text(Phase p);   // "Teaching the model the native chain's sound"

// Four entries; done phases before `current`, pending after. `finished`
// marks all four done.
std::vector<PhaseView> phase_stepper(Phase current, bool finished);

// "about 6 min left", "under a minute left", "estimating".
std::string eta_text(const analyze::TrainerProgress& p);
// "Step 1240 / 3000".
std::string count_text(const analyze::TrainerProgress& p);
double progress_fraction(const analyze::TrainerProgress& p);

// A score the progress line carries; false when it does not.
bool find_score(const analyze::TrainerProgress& p, const char* name, float& out);

// The two cards. `baseline` / `neural` < 0: not known yet. `beats` selects the
// right card's note. Bars run 0 to 2 x the baseline, capped.
ScoreCardView baseline_card(float baseline);
ScoreCardView neural_card(float baseline, float neural, bool beats);

std::string budget_line(Budget b);  // "Fast: about 10 min on GPU, 45 min on CPU."

}  // namespace sonora::ui_tone_match

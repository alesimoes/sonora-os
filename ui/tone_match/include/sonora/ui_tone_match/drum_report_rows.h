// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum feature table from the report's feature rows (spec
// section 4). Rows are grouped by the measure they belong to (Attack, Body,
// Sub, Click / wires, Ring, Decay, Spectrum, Saturation) and a group shows its
// worst row; expanded, every row shows its own residual and gate. The verdict
// is the analyzer's (`passed`, then the residual against its gate): the window
// never re-judges a number. The body pitch is its own row because the stages
// cannot change it: without Voice it is a RESIDUAL, never a pass or a fail
// (ADR-0326 section 3).
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tonematch_drum.h"
#include "sonora/analyze/tonematch_neural.h"
#include "sonora/ui_tone_match/drum_view.h"

namespace sonora::ui_tone_match {

struct DrumMeters {
    std::vector<DrumMeterView> groups;  // the class's groups, in order, always all of them
    DrumMeterView pitch;                // the Body pitch row
    bool has_pitch = false;
};

// The group a feature row belongs to: its id ("attack", "click_wires", ...).
// A name the table does not know gets a group of its own, never dropped.
std::string drum_group_id(const std::string& row_name);
bool is_body_pitch(const std::string& row_name);
// "attack_rise" -> "Rise 10-90 %"; an unknown name is spelled out.
std::string drum_row_label(const std::string& row_name);

// `has_voice`: Voice took part, so the pitch is gated like any other row.
DrumMeters build_drum_meters(const std::vector<analyze::FeatureRow>& rows, analyze::InstrumentClass cls,
                             bool has_voice, bool best_so_far, bool greyed);

// While a fit runs: the trainer's live scores, grouped the same way, with no
// verdict (a score is not a residual against a gate). Groups with no score
// read "not measured", never a zero.
DrumMeters build_live_meters(const std::vector<std::pair<std::string, float>>& scores,
                             analyze::InstrumentClass cls);

// Groups that are measured, scored (not the pitch residual) and not Within.
int count_drum_not_within(const std::vector<DrumMeterView>& groups);

// "Exact capture (C)", "Matched (S)", "Approximate (M)", "Not reached".
std::string drum_tier_text(const analyze::TonematchDrumReport& report);

}  // namespace sonora::ui_tone_match

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The proposal's fader moves (ADR-0315, amendment 2026-12-27): one row per
// track the operator accepts or leaves, the operations that move the accepted
// faders, and the ones that put them back. Only the strip's gain changes: pan,
// mute, input and the rest of the strip are copied as they are, and no region,
// take or clip gain is touched.
//
// A fader is not an Edit > Undo step (ADR-0009 section 3), so what was moved is
// returned to the caller, and restore_fader_ops() takes it back.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_level.h"
#include "sonora/model/operations.h"
#include "sonora/ui_mix_balance/mix_balance_view.h"

namespace sonora::ui_mix_balance {

// A fader further than this from what the analysis read was moved since.
constexpr double kFaderSameDb = 0.05;

struct FaderMove {
    model::Id track = 0;
    float before_db = 0.0f, after_db = 0.0f;
};

// The strip's mix values now; false when the track is not in the session.
using FaderLookup = std::function<bool(const std::string& track_id, model::TrackMix& out)>;
// The track's name, and the fader the analysis read.
using FaderRead = std::function<bool(const std::string& track_id, std::string& name, double& fader_db)>;

bool scope_moves_faders(Scope scope);
LevelRowView level_row(const analyze::LevelMove& move, const std::string& name, double fader_db, bool accepted);

// Appends the moves to `out`. Nothing is appended on a refusal: a track that is
// gone, or a fader moved since the analysis.
bool append_level_ops(const std::vector<analyze::LevelMove>& levels, const FaderRead& read, const FaderLookup& now,
                      model::Compound& out, std::vector<FaderMove>& moved, std::string& why);

// The way back. A fader the operator has moved since stays where they put it
// and is counted in `kept`.
model::Compound restore_fader_ops(const std::vector<FaderMove>& moved, const FaderLookup& now, int& kept);

}  // namespace sonora::ui_mix_balance

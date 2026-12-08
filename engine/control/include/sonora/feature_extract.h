// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session as the Mix Assistant's FeatureBundle JSON (ADR-0307 §4,
// ADR-0155 §2): structure from the snapshot, measurements from the last
// analysis pass. engine/control does not link assistant/, so this writes the
// keys of assistant/feature_bundle_json.h itself, in its order; the test
// reads the assistant's golden file and checks the two key sets match.
//
// What it leaves out on purpose: media paths, plug-in parameter values and
// state, anything that is audio. Insert names are the plug-in's display
// name only.
//
// Nothing is measured here. A track the analysis has no clean result for is
// measured=false with -200 levels; the caller schedules the analysis.
//
// Never on the audio thread: it allocates.
#pragma once

#include <cstddef>
#include <string>

#include "sonora/mix_planner.h"
#include "sonora/model/model.h"

namespace sonora {

// `analysis` may be null (nothing measured yet). The engine's pass gives
// integrated loudness, true peak and crest; loudness range, correlation and
// the band levels it does not measure are written as the codec's defaults
// (0, 1, zeros). The mix itself is not measured by the engine: measured=false.
// MIDI tracks (no audio) and implicit hardware-path buses are left out.
// False, with `error`, on more document tracks than `track_capacity` (the
// engine's, Session::tracks().size()), or more tracks or buses than the
// bundle's caps.
bool extract_features_json(const model::Snapshot& at, const MixAnalysis* analysis,
                           std::size_t track_capacity, std::string& out, std::string& error);

}  // namespace sonora

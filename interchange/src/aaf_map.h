// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// AafDocument to a native session (ADR-0154). Pure: no file, no libaaf.

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/interchange/aaf_document.h"
#include "sonora/interchange/interchange.h"

namespace sonora::interchange {

// Composition slots become audio tracks, a Sequence its regions (a Filler is a
// gap), a Transition a crossfade, a lone fade fade_in/out, clip gain gain_db.
// Positions are converted to `sample_rate` by exact rationals; every rounding
// goes in `report.approximated`, what has no place in the model in
// `report.dropped`. False with `error` set for a document that cannot be
// mapped (no composition, overlapping clips); `out` is then untouched. The
// result has passed model::check_invariants.
//
// Also mapped: stereo (a clip's channels, from one file or two), the track's
// fader, pan, mute and solo (constant, or a lane when automated), clip gain
// (constant, plus a gain line when it varies), clip mute, fade and crossfade
// curves, markers. Media that `options.media_present` cannot find leaves its
// clips out as gaps, one "Missing audio" line each, and its name in `missing`.
struct AafMapOptions {
    AafMediaProbe media_present;                  // null: every source is present
    std::vector<std::string>* missing = nullptr;  // file names, no repeats
};
bool map_aaf(const AafDocument& doc, std::uint32_t sample_rate, model::Snapshot& out,
             ConversionReport& report, std::string& error, const AafMapOptions& options = {});

}  // namespace sonora::interchange

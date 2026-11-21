// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plan step as the operator reads it: one row per changed value, "Track Vox
// gain -1.5 dB -> 0.0 dB" (mix-assistant-window.md sections 4 and 11). Native
// and Claude steps both arrive as op_codec member bytes, so one reader serves
// both: it decodes each member, applies it to a copy of the session the
// interface shows, and reads the difference back with the model's own diff.
// No Qt, no engine; a diff row never edits anything.
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

struct DiffRow {
    std::string subject;   // "Track Vox", "Bus Reverb", "Track Vox send A"
    std::string field;     // "gain", "pan", "send", "bus gain": words, never the wire name
    std::string before;    // "-1.5 dB", "L 30", "-inf"; empty for an added value
    std::string after;
};

struct StepPreview {
    std::vector<DiffRow> rows;
    // Why there are no rows, when the members could not be read against this
    // session; empty when the rows are the whole truth.
    std::string note;
};

// `members` are applied one after another to `at`, as one Compound would.
StepPreview preview_step(const model::Snapshot& at, const std::vector<std::string>& members);

// Where the step's first member sits in the session, for listing steps in the
// order of the mixer: a track's index, a send's track, then the buses after
// the tracks. A member this reads no place from sorts last.
std::size_t step_order(const model::Snapshot& at, const std::vector<std::string>& members);

// "-1.5 dB"; at or below the model's floor "-inf".
std::string format_db(double db);
// "L 30", "C", "R 30": percent of travel.
std::string format_pan(double pan);

}  // namespace sonora::ui

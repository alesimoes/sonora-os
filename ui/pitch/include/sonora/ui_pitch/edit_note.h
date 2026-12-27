// SPDX-License-Identifier: GPL-3.0-or-later
//
// One note of the editor (ADR-0360 section 3): the wire's TuneNote plus what
// was sung there. A note whose settings change nothing is not sent, so the
// engine leaves its audio exactly as recorded.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "sonora/api/pitch_tune.h"
#include "sonora/pitch/analysis.h"
#include "sonora/pitch/plan.h"

namespace sonora::ui_pitch {

struct EditNote {
    api::TuneNote tune;
    double sung_cents = 0.0;  // median of the sung centre, from A4
    // The target was chosen (a drag, Correct, a saved edit). Until then Centre
    // aims at the nearest degree of whatever key is selected.
    bool placed = false;
    // The vibrato that was sung; rate 0 when there was none to speak of.
    double sung_rate_hz = 0.0;
    double sung_depth_cents = 0.0;
    // Where 100 % of the note's move in time is, and how much of it is kept
    // (ADR-0398). tune.move_start and move_end are what is heard.
    int64_t full_start = 0;
    int64_t full_end = 0;
    int timing_pct = 100;
};

// Fills sung_rate_hz and sung_depth_cents from the analysed note the most of
// `n` lies in.
void find_sung_vibrato(const pitch::VoiceAnalysis& a, EditNote& n);

// As sung: no correction, all of the drift and vibrato kept.
api::TuneNote untouched_tune(std::size_t start, std::size_t end);
bool changes_sound(const api::TuneNote& n);
// Where the note's centre sounds: sung + correction * (target - sung).
double sounding_cents(const EditNote& n);

// The lowest and highest target the render can take this note to.
std::pair<double, double> reach(const EditNote& n);
bool same_note(const EditNote& a, const EditNote& b);

// The degree of `key` and `scale` nearest `cents`.
double nearest_degree(double cents, int key, pitch::Scale scale);

// Median of the sung centre over the voiced frames of [start, end), or
// `fallback` when none is voiced.
double sung_median(const pitch::VoiceAnalysis& a, std::size_t start, std::size_t end,
                   double fallback);

// The analysed notes as untouched edit notes. A saved edit list (a tuned
// region reopened) keeps its own spans; analysed notes fill what is left.
std::vector<EditNote> edit_notes(const pitch::VoiceAnalysis& a,
                                 const std::vector<api::TuneNote>& saved, int key,
                                 pitch::Scale scale);

}  // namespace sonora::ui_pitch

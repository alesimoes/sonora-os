// SPDX-License-Identifier: GPL-3.0-or-later
//
// How long a detected note lasts and whether it was palm-muted (ADR-0381
// §1.2). A note ends when its level has fallen 20 dB under its attack, or at
// the next onset. A palm mute decays fast in its first 80 ms (distortion
// holds an open string flat there) and is darker than the part's other notes.
#pragma once

#include <cstdint>

#include "gl_onsets.h"
#include "gl_spectrum.h"

namespace sonora::analyze::guitar_layer {

std::int64_t note_end(const Envelope& env, double rate, std::int64_t onset, std::int64_t next_onset);

// dB the level falls from the attack's peak to 80 ms (scaled to 80 ms when
// the note is shorter).
double attack_drop_db(const Envelope& env, double rate, std::int64_t onset, std::int64_t end);

// Energy above 2 kHz over all of it, in dB; -200 for an empty spectrum.
double high_ratio_db(const Spectrum& s);

// `median_high_db`: the median of high_ratio_db over the part's notes.
bool is_palm_mute(double drop_db, double high_db, double median_high_db);

}  // namespace sonora::analyze::guitar_layer

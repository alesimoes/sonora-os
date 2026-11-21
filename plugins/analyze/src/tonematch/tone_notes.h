// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note-based families of the tone features (ADR-0309 §2): the harmonic
// profile of sustained notes (H2..H7 against H1, odd/even ratio, the way the
// harmonic content moves with the note's level) and the envelope measures
// (crest, onset-to-sustain, 10-90 % decay). Offline only.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/analyze/tone_features.h"

namespace sonora::analyze::tonematch {

struct NoteSpan {
    std::size_t start = 0;  // samples of the tracked signal
    std::size_t end = 0;
    double f0_hz = 0.0;
};

// Monophonic notes of `x` (YIN, de Cheveigne and Kawahara, JASA 111(4),
// 2002, through common/pitch), at least 150 ms long. False with `why` when
// none is found: polyphony and noise are not tracked, and the harmonic
// families are then invalid rather than guessed.
bool track_notes(const std::vector<float>& x, double rate, std::vector<NoteSpan>& notes, std::string& why);

// harmonics.levels_db, odd_even_db and slope_db_per_10db from the notes'
// sustained part (an 8192-sample Hann window after the pick, peak-picked
// within 2.5 % of each harmonic). Levels and ratio need two notes; the slope
// needs three whose levels span 4 dB (a regression of the harmonic-to-
// fundamental ratio on the note level, per 10 dB).
void fill_harmonics(const std::vector<float>& x, double rate, const std::vector<NoteSpan>& notes, FeatureValue& levels,
                    FeatureValue& odd_even, FeatureValue& slope);

// dynamics.crest_db, onset_sustain_db and decay_ms from a 10 ms RMS
// envelope: onsets are 6 dB rises, the sustain is read 200-400 ms after the
// peak, the decay is the time from 90 % to 10 % of the peak amplitude
// (a note that does not fall that far before the next onset or 3 s is left
// out). Onset-sustain and decay are medians over notes and need two.
void fill_dynamics(const std::vector<float>& x, double rate, FeatureValue& crest, FeatureValue& onset_sustain,
                   FeatureValue& decay_ms);

}  // namespace sonora::analyze::tonematch

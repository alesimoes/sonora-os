// SPDX-License-Identifier: GPL-3.0-or-later
//
// vibrato_scale of a harmony voice (ADR-0313 §2): how much of the lead's
// vibrato the voice keeps. 1 is the lead's own, 0 a straight note, 1.5 deeper.
//
// The shifter seam moves a note by one constant, and Rubber Band's real-time
// mode, the only one that takes a changing pitch scale, does not follow a
// 5 Hz change (measured on a +-30 cent vibrato, brain/research/
// 2026-11-21-vocal-glue-harmony-followups.md: it applies it in lumps and
// leaves gaps). So the vibrato is changed before the shift, in two steps:
//   1. split_vibrato: the note's f0 track (cents) is cut into the slow pitch
//      of the note and the deviation from it. The slow pitch is the track
//      smoothed by two 200 ms boxes (a 5 Hz vibrato lands in the first null
//      and is removed 99 %; a portamento or a drift passes), with an odd
//      reflection at the note's ends so a vibrato that starts with the note
//      is still found.
//   2. warp_vibrato: the note's audio is read at the rate 2^((scale - 1) *
//      deviation / 1200), so its pitch moves by (scale - 1) deviations and
//      the played pitch becomes slow + scale * deviation. The reading
//      position is held to the note's own ends (the drift of a zero-mean
//      deviation is under a millisecond; the rest is taken out linearly), so
//      the note keeps its length and its onset. A 32-tap Blackman-windowed
//      sinc (512 phases) does the reading.
// The shift to the harmony degree then runs on the warped audio as ever, with
// the formants preserved. The warp moves the formants by the vibrato's own
// +-1..3 %, which is what a singer's vibrato does.
//
// Offline: allocates.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/analyze/vocal_glue.h"

namespace sonora::analyze::vocalglue {

constexpr double kVibratoBoxS = 0.2;        // each of the two smoothing boxes
constexpr double kVibratoMinNoteS = 0.3;    // shorter notes have no vibrato to speak of
constexpr double kVibratoMinCents = 8.0;    // 95th percentile of |deviation| below this is not vibrato
constexpr double kVibratoMaxCents = 200.0;  // a larger "deviation" is a tracking glitch
constexpr double kVibratoMinVoiced = 0.7;   // fraction of the note's frames that must be voiced
// A scale this close to 1 leaves the note alone.
constexpr double kVibratoNeutral = 0.05;

struct VibratoSplit {
    std::uint64_t first_frame = 0;    // contour frame of dev[0]
    std::vector<float> dev_cents;     // one per contour frame inside the note
    double peak_cents = 0.0;          // 95th percentile of |dev|
};

// False when the note has no usable track (no contour, too short, too little
// voiced) or its deviation is below kVibratoMinCents.
bool split_vibrato(const NoteSegmentation& seg, const VocalNote& note, VibratoSplit& out);

// out = lead[note.start, note.end) with the vibrato scaled; false when
// split_vibrato is false (out untouched).
bool warp_vibrato(const std::vector<float>& lead, const NoteSegmentation& seg, const VocalNote& note, double scale,
                  std::vector<float>& out);

}  // namespace sonora::analyze::vocalglue

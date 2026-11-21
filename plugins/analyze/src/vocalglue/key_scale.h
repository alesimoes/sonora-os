// SPDX-License-Identifier: GPL-3.0-or-later
//
// Key and scale of the song, from audio only (ADR-0313 §2; no MIDI). Two
// votes, both classical:
//
//   - the mix: the chroma/Krumhansl-Schmuckler pass already in this module
//     (ClassicalKeyDetector, ADR-0066), run on the whole mix;
//   - the singer: a pitch-class histogram of the lead's voiced notes, weighted
//     by duration and corrected for the singer's tuning, ranked against the
//     same Krumhansl-Kessler profiles.
//
// A major key and its relative minor share the pitch set, so for diatonic
// harmony they are the same answer: when the votes name the same set, the
// mix's tonic and mode win (it hears the bass and the chords) and the
// confidence rises (1 - (1-a)(1-b)). When they name different sets, the
// more confident vote wins and the confidence falls to half the gap between
// them, which is under the 0.5 line for any close call: the operator must
// confirm. Key detection is not solved (about 74 % on a public benchmark;
// brain/research/2026-11-20-vocal-glue-ai.md); the number is a hint, never
// a fact. Offline: allocates.
#pragma once

#include <atomic>
#include <string>

#include "sonora/analyze/harmony_spec.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::vocalglue {

struct KeyVote {
    KeyEstimate key;
    bool valid = false;
};

// The singer's vote alone.
KeyVote vote_from_notes(const NoteSegmentation& notes);

// The mix's vote alone (mono mix at its own rate). Invalid, not an error,
// when the mix is silent or has no tonal content.
bool vote_from_mix(const MonoBuffer& mix, const std::atomic<bool>* cancel, KeyVote& out, std::string& error);

// True when two keys use the same seven pitch classes.
bool same_pitch_set(const KeyEstimate& a, const KeyEstimate& b);

// The rule in the header comment. False only when neither vote is valid.
bool combine_votes(const KeyVote& mix, const KeyVote& singer, KeyEstimate& out, std::string& error);

}  // namespace sonora::analyze::vocalglue

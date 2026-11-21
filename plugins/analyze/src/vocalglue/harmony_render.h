// SPDX-License-Identifier: GPL-3.0-or-later
//
// The harmony layer's render (ADR-0313 §3, §4): one mono buffer per voice
// made from the lead itself and nothing else.
//
// Per voice, per segment of the lead:
//   - a voiced note inside the key moves by the voice's number of scale
//     degrees (degree_shift_semitones), taken from the note's own pitch so
//     the singer's intonation survives; the shift goes through the injected
//     pitch::PitchShifter with the formants preserved (+ formant_st);
//   - an unvoiced segment or a voiced note outside the key follows the lead
//     in unison, 6 dB below the voice's level, so sibilants never stack;
//   - humanise: a seeded onset offset (+-timing_ms) and a seeded pitch offset
//     (+-cents) per note. Same seed, same samples.
// The voice is then high-passed at low_cut_hz. The lead is read-only.
//
// vibrato_scale is validated and carried in the spec but NOT applied yet:
// the seam shifts a note by one constant, so the lead's vibrato passes
// through at 1.0 (UNMET PLAN BAR of ai.vocal_glue PR-B; see ADR-0313).
//
// Offline: allocates, polls RenderProgress between chunks.
#pragma once

#include "sonora/analyze/vocal_glue.h"

namespace sonora::analyze::vocalglue {

// One RB call renders at most this many notes (api::kMaxPitchNotes).
constexpr std::size_t kNotesPerShift = 64;
// Placement fade, ms: long enough to stop a click, short enough that two
// touching notes lose no audible level.
constexpr double kPlaceFadeMs = 2.0;
// Audio either side of a chunk handed to the shifter so the first and last
// note have the context their stretcher needs.
constexpr std::size_t kChunkPad = 4096;
// The unison follow of unvoiced and out-of-key material, relative to the voice.
constexpr double kUnisonFollowDb = -6.0;

class OfflineHarmonyRenderer final : public HarmonyRenderer {
public:
    bool render(const MonoBuffer& lead, const NoteSegmentation& notes, const HarmonySpec& spec,
                pitch::PitchShifter& shifter, RenderProgress& progress, HarmonyRenderResult& out,
                std::string& error) override;
};

}  // namespace sonora::analyze::vocalglue

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real FeatureExtractor (ADR-0309 §2): fills the families a profile
// lists from a mono signal. A value it cannot measure stays invalid.
//
// Pitch tracking is the one expensive step (about a tenth of a second for
// 20 s), and a search runs it for every candidate. Our own side of the
// comparison is the operator's DI through a chain, whose notes are the DI's
// notes, so a search's extractor takes them as a hint (set_note_hint) and the
// reference's extractor finds its own. Offline only.
#pragma once

#include <optional>
#include <vector>

#include "sonora/analyze/tone_search.h"
#include "tone_notes.h"

namespace sonora::analyze::tonematch {

class ToneFeatureExtractor final : public FeatureExtractor {
public:
    bool extract(const MonoBuffer& audio, const InstrumentProfile& profile, FeatureSet& out,
                 std::string& error) override;

    // Notes of the audio to be measured, in samples at kAnalysisRate; with a
    // hint the extractor does not track pitch. clear_note_hint() undoes it.
    void set_note_hint(std::vector<NoteSpan> notes) { hint_ = std::move(notes); }
    void clear_note_hint() { hint_.reset(); }

private:
    std::optional<std::vector<NoteSpan>> hint_;
};

// The notes of a DI, at the analysis rate and level, for set_note_hint().
// An empty result is a valid hint (a DI with no trackable note: the
// harmonic families are then invalid on our side).
std::vector<NoteSpan> di_note_hint(const MonoBuffer& di);

}  // namespace sonora::analyze::tonematch

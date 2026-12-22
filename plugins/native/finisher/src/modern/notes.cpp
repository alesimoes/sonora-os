// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/notes.h"

#include <cmath>

namespace sonora::finisher::modern {

bool note_neutral(const NoteAsk& ask) noexcept { return !std::isfinite(ask.db) || ask.db == 0.0f; }

bool notes_neutral(const NotesAsk& ask) noexcept {
    for (const NoteAsk& n : ask.notes)
        if (!note_neutral(n)) return false;
    return true;
}

bool NotesStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    return sample_rate > 0.0 && channels > 0;
}

void NotesStage::reset() noexcept {}

// Inert until PR C (header): no value touches the buffer.
void NotesStage::process(float* const*, std::uint32_t, const NotesAsk&) noexcept {}

}  // namespace sonora::finisher::modern

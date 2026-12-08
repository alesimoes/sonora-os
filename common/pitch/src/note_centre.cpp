// SPDX-License-Identifier: GPL-3.0-or-later
// Stub until slice D2 of ADR-0360 lands the centre contour and the notes.
#include "sonora/pitch/analysis.h"

namespace sonora::pitch {

void centre_contour(const Contour& contour, const NoteConfig&, std::vector<float>& centre) {
    centre.clear();
    for (const PitchFrame& f : contour.frames) centre.push_back(f.cents);
}

bool segment_voice_notes(const std::vector<float>&, const Contour&, const std::vector<float>&,
                         const NoteConfig&, std::vector<VoiceNote>& notes, std::string& why) {
    notes.clear();
    why = "note segmentation is not built yet (ADR-0360 slice D2)";
    return false;
}

}  // namespace sonora::pitch

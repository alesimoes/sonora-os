// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Pitch editor plays before Apply, and what it hears in another track
// (ADR-0398 sections 4 and 5). Both run off the interface's thread: a phrase
// holds copies of what it needs from the model.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/ui_pitch/pitch_editor_model.h"
#include "sonora/ui_pitch/pitch_view.h"

namespace sonora::ui_pitch {

struct Phrase {
    std::shared_ptr<const std::vector<float>> mono;  // the whole take
    pitch::VoiceAnalysis analysis;
    pitch::TargetContour target;
    bool edited = false;  // false: the take's own pitch
    pitch::TimeMap map;
    uint64_t from = 0, to = 0;  // as heard; as sung with an empty map
};

// The selected notes, or what `shown` holds without a selection; `sung` asks
// for the take, else the edit. At most 30 s.
Phrase phrase_to_play(const PitchEditorModel& model, const TimeWindow& shown, bool sung,
                      std::shared_ptr<const std::vector<float>> mono);
bool render(const Phrase& phrase, std::vector<float>& out, std::string& why);

// Where notes or hits begin in another track's audio, in samples.
std::vector<uint64_t> onset_places(const std::vector<float>& mono, uint32_t rate);

}  // namespace sonora::ui_pitch

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Short files for the preview voice, which plays a path: one sample of a kit,
// or the moment of a song a hit was cut from. Control thread only.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/drumkit/kit.h"

namespace sonora::ui_drum_kit {

// A new name in `dir` (created), never an existing file.
std::string new_clip_path(const std::string& dir);

bool write_sample_clip(const drumkit::DrumKit& kit, drumkit::Drum drum, const std::string& out, std::string& error);

// `seconds` of `source` from half a second before `onset_frame` (source rate).
bool write_song_clip(const std::string& source, std::int64_t onset_frame, double seconds, const std::string& out,
                     std::string& error);

}  // namespace sonora::ui_drum_kit

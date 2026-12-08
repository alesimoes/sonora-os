// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio the Pitch editor listens to: the same mix of the same channels the
// engine analyses when it renders the tune (engine/pitch/src/tune_render.cpp),
// so the notes on screen are the notes that get moved.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// False with `why` when the engine would refuse to tune a region playing
// these channels: more than one file, or not its file's channels in order.
bool tunable_channels(const std::vector<::sonora::model::SourceRef>& channels,
                      const std::string& region_name, std::string& why);

// The mono mix of the file's first `region_channels` channels over
// [start, start + length). Safe off the interface's thread.
bool read_take_mono(const std::string& wav, uint64_t start, uint64_t length,
                    std::size_t region_channels, std::vector<float>& mono, uint32_t& rate,
                    std::string& why);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `askt` chunk of a kit file (kit_file.h): the kit without its audio.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/drumkit/kit.h"

namespace sonora::drumkit {

bool kit_to_json(const DrumKit& kit, std::string& text, std::string& error);
// Fills everything but the audio; `frames` gets each sample's length, in the
// file's order.
bool kit_from_json(std::string_view text, DrumKit& kit, std::vector<std::size_t>& frames, std::string& error);

}  // namespace sonora::drumkit

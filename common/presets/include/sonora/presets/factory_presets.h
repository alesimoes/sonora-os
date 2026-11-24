// SPDX-License-Identifier: GPL-3.0-or-later
//
// The presets that ship with Sonora (ADR-0330 §4, factory tier), defined in
// code so the files are generated, never hand-edited: the `sha256` member of
// a file is the hash of its canonical bytes, and only the codec can compute
// it. `sonora_make_factory_presets` writes them; the same call twice gives
// byte-identical files (fixed `created`, no clock, no random).
//
// Today's entries are hand-set starting points (generator tool
// "hand-authored"), not search results: the ADR-0309 search that would
// replace them needs a build host and a licensed reference set (plan
// ai.presets_agent section 5). They carry no measured targets and say so in
// their notes. Names are descriptive character names, never a product,
// artist or band (ADR-0004/0011).
#pragma once

#include <vector>

#include "sonora/presets/preset.h"

namespace sonora::presets {

// Every factory preset of `family`, in a fixed order; empty for a family
// that ships none yet.
std::vector<Preset> factory_presets(Family family);

}  // namespace sonora::presets

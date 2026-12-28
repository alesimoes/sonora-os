// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a hit document to audio: one sample to audition, or the kit (plan §3.4
// `audition` and `build`). Both cut the same way, so what was heard is what is
// saved. Offline only; allocates and reads the files the document names.
#pragma once

#include <string>

#include "sonora/drumkit/hit_doc.h"
#include "sonora/drumkit/kit.h"

namespace sonora::analyze::drumkit_extract {

// `id`: a hit's number, or "composite-" and the drum's word ("composite-floor_tom").
bool render_audition(const drumkit::HitDoc& doc, const std::string& id, drumkit::Sample& out, std::string& error);

// The document's choice per drum; the kit has passed check_kit().
bool build_kit(const drumkit::HitDoc& doc, const std::string& name, drumkit::DrumKit& kit, std::string& error);

}  // namespace sonora::analyze::drumkit_extract

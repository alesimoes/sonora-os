// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Pro Tools writes a stereo track as two mono AAF slots: the same name (or
// one that differs by an L/R marker, see stereo_names.h), the same clips at the same positions, one file per side.
// This folds each such pair into one 2-channel slot (ADR-0154), the way the
// .ptx import does. Pure: a document in, slots out.

#include <cstdint>
#include <vector>

#include "sonora/interchange/aaf_document.h"
#include "sonora/interchange/interchange.h"

namespace sonora::interchange::aaf_detail {

// `mob`'s slots with each adjacent left/right mono pair folded into one
// stereo slot. The left slot supplies fader, pan, mute, solo, markers, clip
// gain, fades and transitions; what the right slot had different is said in
// `report.approximated`, one line per pair. Slots that are not a pair pass
// through unchanged. Clip edges up to 32 samples apart still fold; the
// report gives the largest gap.
std::vector<AafSlot> fold_stereo_pairs(const AafDocument& doc, const AafMob& mob,
                                       std::uint32_t sample_rate, ConversionReport& report);

}  // namespace sonora::interchange::aaf_detail

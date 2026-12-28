// SPDX-License-Identifier: GPL-3.0-or-later
//
// One hit cut out as a kit sample: it starts just before the anchor
// (dsp/drum_anchor.h, the definition the trigger also uses) and ends before
// the next hit, both faded. Nothing else is done to the audio. Offline only.
#pragma once

#include <cstddef>
#include <vector>

namespace sonora::analyze::drumkit_extract {

struct Cut {
    std::vector<float> audio;  // mono, 48 kHz
    double anchor = 0.0;       // frames into `audio`
    std::size_t usable = 0;    // frames before the fade out
    std::size_t mark = 0;      // the detector's onset, in frames of `audio`
};

// `end`: where the clean stretch ends (exclusive), in frames of `mono48`.
Cut cut_hit(const std::vector<float>& mono48, std::size_t onset, std::size_t end);

// Raised-cosine fade over the last `frames` of `x`.
void fade_out(std::vector<float>& x, std::size_t frames);

}  // namespace sonora::analyze::drumkit_extract

// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a reviewed note list to the layer's audio (ADR-0381 §1.4): synthesize
// the sounding notes, shape toward the target (the reference's bands, or the
// guitar's plus the built-in offsets), keep the fizz rule, set the level
// under the guitar. Offline; allocates.
#pragma once

#include <string>
#include <vector>

#include "gl_audio.h"
#include "gl_shape.h"
#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer {

struct LayerAudio {
    std::vector<float> samples;   // mono, a.length frames at a.sample_rate
    ShapeResult shape;
};

// `guitar` at a.sample_rate (the analysed bounce); `reference` any rate, or
// null. False with `error` for a document that does not validate, a guitar of
// another rate, or no note to play.
bool render_layer(const api::LayerAnalysis& a, const Mono& guitar, const Mono* reference, LayerAudio& out,
                  std::string& error);

}  // namespace sonora::analyze::guitar_layer

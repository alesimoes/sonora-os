// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_render.h"

#include <cmath>

#include "gl_synth.h"

namespace sonora::analyze::guitar_layer {

bool render_layer(const api::LayerAnalysis& a, const Mono& guitar, const Mono* reference, LayerAudio& out,
                  std::string& error) {
    if (!api::validate_layer_analysis(a, error)) {
        error = "guitar-layer: " + error;
        return false;
    }
    if (std::fabs(guitar.rate - a.sample_rate) > 0.5) {
        error = "guitar-layer: the guitar is not at the analysis's rate";
        return false;
    }
    if (api::layer_sounding_count(a) == 0) {
        error = "guitar-layer: every note is muted; there is nothing to render";
        return false;
    }
    out.samples = synthesize_layer(a);
    const Bands g = measure_bands(guitar.samples, guitar.rate);
    Bands r;
    if (reference) r = measure_bands(reference->samples, reference->rate);
    const ShapeTarget t = layer_target(g, reference ? &r : nullptr, a.settings);
    if (!shape_layer(out.samples, a.sample_rate, t, a.settings, out.shape, error)) return false;
    if (!set_level(out.samples, guitar.samples, a.settings.level_db)) out.shape.notes.push_back("the guitar is silent: the layer keeps its own level");
    return true;
}

}  // namespace sonora::analyze::guitar_layer

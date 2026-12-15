// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analyser's fake for AS Guitar Layer (ADR-0381): a fixed, valid document
// with every kind of note the window shows (single notes, a power chord, a
// palm-muted chug, a low-confidence three-voice chord muted by the
// threshold), so the interface and render slices test against the contract
// before the analyser runs. Placing the render needs no fake of its own: it
// is mix.plan.apply, which FakeEngine already answers.
#pragma once

#include "sonora/api/guitar_layer.h"

namespace sonora::api::testing {

// Two seconds at 48 kHz on strip 12, "Gtr Bus", not rendered.
LayerAnalysis fake_layer_analysis();
// The same, as the render writes it back: render names
// "Audio Files/Gtr Bus Layer.wav" and its sidecar.
LayerAnalysis fake_rendered_layer();

}  // namespace sonora::api::testing

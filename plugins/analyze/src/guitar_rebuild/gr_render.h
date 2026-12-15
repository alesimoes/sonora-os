// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offline render of a proposal (ADR-0379 §3): the guitar through the
// corrective AS EQ, then each layer (send -> AS EQ band-pass and notch -> AS
// Saturator -> AS Imager when the width is not 100) summed back at its send
// level. It drives the same native processors the host runs, through the
// tonematch renderer (latency compensated stage by stage), so the prediction
// is what Apply will sound like, not a model of it. Sends are taken after the
// corrective EQ (post-insert); the Imager keeps the lows (width_low 100) and
// sets mid and high to the layer's width.
// Offline only; allocates.
#pragma once

#include <memory>
#include <string>

#include "chain_renderer.h"
#include "gr_audio.h"
#include "sonora/api/guitar_rebuild.h"

namespace sonora::analyze::guitar_rebuild {

class ProposalRenderer {
public:
    ProposalRenderer();
    // `out` has the length and rate of `in`. More than four bells chain over
    // AS EQ inserts (the plugin has four). Fails for a plugin that refuses a value.
    bool render(const api::RebuildProposal& p, const StereoBuffer& in, StereoBuffer& out, std::string& error);

private:
    tonematch::NativeChainRenderer main_;
    std::unique_ptr<tonematch::NativeChainRenderer> layers_[api::kMaxRebuildLayers];
};

}  // namespace sonora::analyze::guitar_rebuild

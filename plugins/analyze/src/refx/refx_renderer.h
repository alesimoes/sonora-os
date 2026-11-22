// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX pass's RefxChainRenderer (ADR-0339 §3): our native
// processors, the same code the host runs, through the one renderer the
// tonematch and master passes already use (ADR-0309 §4, ADR-0318 §5). It adds
// only what this pass needs, reverb and chorus, through the renderer's
// `extra_processor` seam, so what tonematch may render does not change.
// Stereo, latency compensated, same length as the input. Offline only.
#pragma once

#include <string>
#include <vector>

#include "chain_renderer.h"
#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze {

class RefxNativeRenderer final : public RefxChainRenderer {
public:
    RefxNativeRenderer();
    bool render(const std::vector<RefxChainStep>& steps, const RefxStereo& dry, RefxStereo& out,
                std::string& error) override;

private:
    tonematch::NativeChainRenderer renderer_;
};

}  // namespace sonora::analyze

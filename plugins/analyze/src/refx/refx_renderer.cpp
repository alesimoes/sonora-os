// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_renderer.h"

#include "sonora/native/chorus.h"
#include "sonora/native/reverb.h"

namespace sonora::analyze {

namespace {

tonematch::RenderResolvers resolvers() {
    tonematch::RenderResolvers r;
    r.extra_processor = [](const std::string& plugin) -> std::unique_ptr<native::Processor> {
        if (plugin == "reverb") return native::make_reverb();
        if (plugin == "chorus") return native::make_chorus();
        return nullptr;
    };
    return r;
}

}  // namespace

RefxNativeRenderer::RefxNativeRenderer() : renderer_(resolvers()) {}

bool RefxNativeRenderer::render(const std::vector<RefxChainStep>& steps, const RefxStereo& dry, RefxStereo& out,
                                std::string& error) {
    ChainProposal chain;
    for (const RefxChainStep& s : steps) {
        ProposalStep p;
        p.plugin_id = s.plugin_id;
        for (const RefxParam& q : s.params) p.params.push_back({q.id, q.value});
        chain.steps.push_back(std::move(p));
    }
    out.sample_rate = dry.sample_rate;
    out.left = dry.left;
    out.right = dry.right;
    std::vector<std::vector<float>> channels;
    channels.push_back(std::move(out.left));
    channels.push_back(std::move(out.right));
    if (!renderer_.render_planar(chain, channels, dry.sample_rate, error)) return false;
    out.left = std::move(channels[0]);
    out.right = std::move(channels[1]);
    return true;
}

}  // namespace sonora::analyze

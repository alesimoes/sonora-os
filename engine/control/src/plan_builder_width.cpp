// SPDX-License-Identifier: GPL-3.0-or-later
#include "plan_builder_width.h"

namespace sonora {

namespace {

// The track's own chain, the only kind that widens: a return's and the
// Master's are stereo already (ADR-0244).
template <typename F>
void each_track_chain(PlaybackPlan& plan, const std::vector<ChainBinding>& bindings, F&& f) {
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        PlanNode& n = plan.nodes[ni];
        if (n.kind != NodeKind::InsertChain || n.strip != ChainStrip::Track || n.track >= plan.track_count) {
            continue;
        }
        const uint32_t t = plan.tracks[n.track].engine_track;
        if (t < bindings.size()) f(n, plan.tracks[n.track], bindings[t]);
    }
}

}  // namespace

void apply_chain_widths(PlaybackPlan& plan, const std::vector<ChainBinding>& bindings) {
    each_track_chain(plan, bindings, [](PlanNode& n, PlanTrack& pt, const ChainBinding&) {
        if (n.out_channels > pt.channels) pt.out_channels = n.out_channels;
    });
}

std::vector<uint8_t> stereo_out_tracks(const PlaybackPlan& plan, uint32_t engine_tracks) {
    std::vector<uint8_t> out(engine_tracks, 0);
    for (uint32_t t = 0; t < plan.track_count; ++t) {
        const PlanTrack& pt = plan.tracks[t];
        if (pt.engine_track < engine_tracks && pt.out_channels > pt.channels) out[pt.engine_track] = 1;
    }
    return out;
}

void apply_key_widths(PlaybackPlan& plan, const std::vector<ChainBinding>& bindings) {
    each_track_chain(plan, bindings, [](PlanNode& n, PlanTrack&, const ChainBinding& b) {
        if (n.key_channels != 0 && b.key_channels != 0) n.key_channels = b.key_channels;
    });
}

}  // namespace sonora

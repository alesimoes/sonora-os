// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a soloed aux return lets through (ADR-0024 §4 and its amendment of
// 2026-12-27). A strip that plays only because it feeds the soloed return
// plays only on the way there: soloing a reverb plays the reverb, not the dry
// tracks that send to it. A strip soloed or solo safe itself, and every
// return it plays through, keeps all its outputs.
#include <cstring>

#include "sonora/session.h"

namespace sonora {

void Session::open_solo_routes() noexcept SONORA_RT {
    const std::size_t strips = tracks_.size() + max_buses_;
    std::memset(feeds_track_.get(), 0, tracks_.size());
    std::memset(feeds_only_.get(), 0, strips);
    for (std::size_t s = 0; s < strips; ++s) strip_dry_[s] = 1.0f;
}

void Session::feeds_solo(const PlaybackPlan& plan) noexcept SONORA_RT {
    std::memset(feeds_node_.get(), 0, plan.node_count);
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        if (node.kind == NodeKind::AuxFader && node.track < max_buses_ && aux_solo_[node.track] != 0) {
            feeds_node_[ni] = 1;
        }
    }
    // Edges go from an earlier node to a later one, so one pass from the end
    // reaches everything upstream of a soloed return.
    for (uint32_t ni = plan.node_count; ni-- > 0;) {
        if (feeds_node_[ni] == 0) continue;
        const PlanNode& node = plan.nodes[ni];
        const bool strip = node.kind == NodeKind::TrackOut || node.kind == NodeKind::TrackSource ||
                           (node.kind == NodeKind::InsertChain && node.strip == ChainStrip::Track) ||
                           node.kind == NodeKind::TrackFader;
        if (strip) feeds_track_[plan.tracks[node.track].engine_track] = 1;
        for (uint32_t k = 0; k < node.input_edge_count; ++k) {
            feeds_node_[plan.edges[node.first_input_edge + k].from_node] = 1;
        }
    }
    keep_solo_routes(plan);
}

void Session::keep_solo_routes(const PlaybackPlan& plan) noexcept SONORA_RT {
    // And one from the start: what a strip soloed for itself plays through.
    // A strip's output is marked in feeds_node_ at its fader, its sends at
    // the node before it, so the two tell which of them leads to the solo.
    const auto tracks_n = static_cast<uint32_t>(tracks_.size());
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        const bool from_track = node.kind == NodeKind::TrackOut || node.kind == NodeKind::TrackSource;
        bool kept = false;
        if (from_track) {
            const TrackMixView v = mix_view(plan, plan.tracks[node.track].engine_track);
            kept = v.solo || v.solo_safe;
        } else if (node.kind == NodeKind::AuxSum) {
            kept = node.track < max_buses_ && aux_solo_[node.track] != 0;
        }
        // A chain's second edge is its key: what is soloed there is not heard.
        const uint32_t edges = node.kind == NodeKind::InsertChain && node.input_edge_count > 1
                                   ? 1
                                   : node.input_edge_count;
        for (uint32_t k = 0; !kept && k < edges; ++k) {
            kept = keeps_node_[plan.edges[node.first_input_edge + k].from_node] != 0;
        }
        keeps_node_[ni] = kept ? 1 : 0;
        if (kept) continue;
        if (from_track || node.kind == NodeKind::TrackFader) {
            const uint32_t e = plan.tracks[node.track].engine_track;
            if (feeds_track_[e] == 0) continue;
            feeds_only_[e] = 1;
            if (node.kind != NodeKind::TrackSource) strip_dry_[e] = feeds_node_[ni] != 0 ? 1.0f : 0.0f;
        } else if (node.kind == NodeKind::AuxSum && node.track < max_buses_) {
            feeds_only_[tracks_n + node.track] = feeds_node_[ni];
        } else if (node.kind == NodeKind::AuxFader && node.track < max_buses_) {
            const uint32_t s = tracks_n + node.track;
            if (feeds_only_[s] != 0 && feeds_node_[ni] == 0) strip_dry_[s] = 0.0f;
        }
    }
}

bool Session::send_solo_cut(const PlaybackPlan& plan, const PlanEdge& edge,
                            uint32_t strip) const noexcept SONORA_RT {
    return strip < tracks_.size() + max_buses_ && feeds_only_[strip] != 0 &&
           edge.to_node < plan.node_count && feeds_node_[edge.to_node] == 0;
}

}  // namespace sonora

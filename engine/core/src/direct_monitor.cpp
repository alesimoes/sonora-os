// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/direct_monitor.h"

#include <cstring>

namespace sonora {

namespace {
constexpr float kNoPath = -1.0f;
}

void DirectMonitor::prepare(uint32_t tracks, uint32_t nodes, uint32_t max_block) {
    tracks_ = tracks;
    max_block_ = max_block;
    node_gain_.reset(new float[static_cast<std::size_t>(nodes) + 1]());
    path_from_.reset(new float[static_cast<std::size_t>(tracks) + 1]());
    path_to_.reset(new float[static_cast<std::size_t>(tracks) + 1]());
    takes_.reset(new uint8_t[static_cast<std::size_t>(tracks) + 1]());
    from_.reset(new float[static_cast<std::size_t>(tracks) + 1]());
    to_.reset(new float[static_cast<std::size_t>(tracks) + 1]());
    weighed_.reset(new uint64_t[static_cast<std::size_t>(tracks) + 1]());
    sum_.reset(new float[2 * static_cast<std::size_t>(max_block)]());
}

void DirectMonitor::begin(bool allowed) noexcept SONORA_RT {
    level_from_ = level_to_;
    level_to_ = on() && allowed ? 1.0f : 0.0f;
}

void DirectMonitor::follow_paths(const PlaybackPlan& plan, uint32_t tracks, const float* bus_gain,
                                 uint32_t buses) noexcept SONORA_RT {
    for (uint32_t e = 0; e < tracks_; ++e) {
        // Off until now: what was last followed is stale, or never was, and a
        // ramp from it would dip under the crossfade.
        path_from_[e] = level_from_ > 0.0f ? path_to_[e] : kNoPath;
        path_to_[e] = kNoPath;
    }
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) node_gain_[ni] = kNoPath;
    // Edges go from an earlier node to a later one: one pass from the end.
    for (uint32_t ni = plan.node_count; ni-- > 0;) {
        const PlanNode& node = plan.nodes[ni];
        if (node.kind == NodeKind::BusSum) node_gain_[ni] = 1.0f;
        float gain = node_gain_[ni];
        if (gain < 0.0f) continue;
        if (node.kind == NodeKind::TrackOut || node.kind == NodeKind::TrackFader) {
            const uint32_t e = plan.tracks[node.track].engine_track;
            if (e < tracks && e < tracks_) path_to_[e] = gain;
            continue;
        }
        if (node.kind == NodeKind::AuxFader && node.track < buses) gain *= bus_gain[node.track];
        // A chain's second edge is its key, which is no output.
        const uint32_t edges = node.kind == NodeKind::InsertChain && node.input_edge_count > 1
                                   ? 1
                                   : node.input_edge_count;
        for (uint32_t k = 0; k < edges; ++k) {
            const PlanEdge& edge = plan.edges[node.first_input_edge + k];
            if (edge.send == kNoSend) node_gain_[edge.from_node] = gain;
        }
    }
}

void DirectMonitor::set_monitored(uint32_t e, bool monitored) noexcept SONORA_RT {
    const bool takes = active() && path_to_[e] >= 0.0f && (monitored || to_[e] > 0.0f);
    takes_[e] = takes ? 1 : 0;
    if (!takes) to_[e] = 0.0f;
    // A path that has just appeared has nothing to ramp from.
    if (path_from_[e] < 0.0f) path_from_[e] = path_to_[e];
}

void DirectMonitor::begin_mix(uint64_t stamp, uint32_t n, uint32_t done,
                              uint32_t block) noexcept SONORA_RT {
    if (!active()) return;
    stamp_ = stamp;
    n_ = n < max_block_ ? n : max_block_;
    done_ = done;
    block_ = block != 0 ? block : 1;
    std::memset(sum_.get(), 0, n_ * sizeof(float));
    std::memset(sum_.get() + max_block_, 0, n_ * sizeof(float));
}

void DirectMonitor::weigh(uint32_t e, float share) noexcept SONORA_RT {
    const float a = static_cast<float>(done_ + n_) / static_cast<float>(block_);
    from_[e] = to_[e];
    to_[e] = share * (level_from_ + (level_to_ - level_from_) * a);
    weighed_[e] = stamp_;
}

void DirectMonitor::add(uint32_t e, const float* const in[2]) noexcept SONORA_RT {
    if (n_ == 0) return;
    const float span = 1.0f / static_cast<float>(n_);
    const float callback = 1.0f / static_cast<float>(block_);
    const float w0 = from_[e];
    const float dw = to_[e] - w0;
    const float p0 = path_from_[e];
    const float dp = path_to_[e] - p0;
    float* const l = sum_.get();
    float* const r = sum_.get() + max_block_;
    for (uint32_t i = 0; i < n_; ++i) {
        const float w = w0 + dw * (static_cast<float>(i + 1) * span);
        const float p = p0 + dp * (static_cast<float>(done_ + i + 1) * callback);
        l[i] += in[0][i] * (w * p);
        r[i] += in[1][i] * (w * p);
    }
}

void DirectMonitor::leave(uint32_t e, float* const out[2], uint32_t n) const noexcept SONORA_RT {
    // A source dropped by the graph's fence did not weigh this span: hold
    // the last weight rather than run its ramp again.
    const float w1 = to_[e];
    const float w0 = weighed_[e] == stamp_ ? from_[e] : w1;
    if (n == 0 || (w0 == 0.0f && w1 == 0.0f)) return;
    const float span = 1.0f / static_cast<float>(n);
    for (uint32_t i = 0; i < n; ++i) {
        const float g = 1.0f - (w0 + (w1 - w0) * (static_cast<float>(i + 1) * span));
        out[0][i] *= g;
        out[1][i] *= g;
    }
}

void DirectMonitor::sum_into(float* left, float* right, float gain_from,
                             float gain_to) const noexcept SONORA_RT {
    if (!active()) return;
    const float callback = 1.0f / static_cast<float>(block_);
    const float* const l = sum_.get();
    const float* const r = sum_.get() + max_block_;
    for (uint32_t i = 0; i < n_; ++i) {
        const float g =
            gain_from + (gain_to - gain_from) * (static_cast<float>(done_ + i + 1) * callback);
        if (left != nullptr) left[i] += l[i] * g;
        if (right != nullptr) right[i] += r[i] * g;
    }
}

}  // namespace sonora

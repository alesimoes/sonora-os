// SPDX-License-Identifier: GPL-3.0-or-later
//
// Low latency monitoring's part of Session::process() (ADR-0394): which
// tracks are hearing their input this callback, and by what path.
#include "sonora/session.h"

namespace sonora {

void Session::begin_direct(const PlaybackPlan& plan) noexcept SONORA_RT {
    // A real-time bounce prints a monitored input with the mix, delayed as
    // the mix is, whatever the operator hears.
    const bool bouncing = master_tap_.load(std::memory_order_acquire) != nullptr;
    direct_.begin(plan_valid_ && !bouncing);
    if (!direct_.active() || !plan_valid_) return;
    const auto tracks_n = static_cast<uint32_t>(tracks_.size());
    // Mute and solo as the callback resolved them. A return's volume lane is
    // not followed: only its fader.
    for (uint32_t b = 0; b < max_buses_; ++b) {
        direct_bus_[b] = aux_open_[b] * aux_level_[b] * strip_dry_[tracks_n + b];
    }
    direct_.follow_paths(plan, tracks_n, direct_bus_.get(), max_buses_);
    const bool input_only = input_only_.load(std::memory_order_relaxed);
    for (uint32_t e = 0; e < tracks_n; ++e) {
        const TrackMixView v = mix_view(plan, e);
        // Where render_source_raw() may play the input; how much of it does
        // is monitor_pos_, read after it.
        const bool monitored =
            v.monitor == Track::Monitor::Input ||
            (v.armed && (v.monitor == Track::Monitor::Auto ||
                         (input_only && v.monitor != Track::Monitor::Off)));
        direct_.set_monitored(e, monitored);
    }
}

float* Session::monitor_output(const PlaybackPlan& plan, const backend::AudioBlock& block,
                               uint32_t side, uint32_t offset) noexcept SONORA_RT {
    const uint32_t o = plan.monitor_out[side];
    return o < block.output_count ? block.outputs[o] + offset : nullptr;
}

}  // namespace sonora

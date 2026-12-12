// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters' place in a track's chain (ADR-0371): after the source
// (the input or the playback, at the track's own width), before the
// inserts and the fader. Every render runs this one function, live, render
// in place and the offline bounce alike, so they agree by construction.
#include "sonora/session.h"

namespace sonora {

bool Session::render_source(const PlaybackPlan& plan, const PlanNode& node,
                            const backend::AudioBlock& block, uint32_t offset, uint32_t n,
                            bool rolling, bool recording, uint64_t from,
                            float* const out[2]) noexcept SONORA_RT {
    const bool stereo =
        render_source_raw(plan, node, block, offset, n, rolling, recording, from, out);
    filter_source(plan, plan.tracks[node.track].engine_track, stereo, out, n);
    return stereo;
}

void Session::filter_source(const PlaybackPlan& plan, uint32_t e, bool stereo,
                            float* const out[2], uint32_t n) noexcept SONORA_RT {
    if (e >= tracks_.size()) return;
    dsp::TrackFilterBank& bank = track_filters_[e];
    bank.set_target(dsp::unpack_track_filters(tracks_[e]->filters()));
    const uint64_t owner = e < plan.track_mix_count ? plan.track_mix[e].track : uint64_t{0};
    if (filter_owner_[e] != owner) {
        filter_owner_[e] = owner;
        bank.snap();
    }
    bank.process(out, stereo ? 2 : 1, n);
}

}  // namespace sonora

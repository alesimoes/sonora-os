// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lanes that are not a track's volume, pan or plugin on the audio
// thread (ADR-0027 §10): a track's mute lane, the aux returns' and the
// Master's lanes through StripAutomation, and the sends' lanes. Kept out of
// automation_apply.cpp, which holds the tracks' lanes and rides.
#include <cstdint>

#include "sonora/chain_key.h"
#include "sonora/session.h"

namespace sonora {

void Session::strip_lags(const PlaybackPlan& plan) noexcept SONORA_RT {
    const auto tracks_n = static_cast<uint32_t>(tracks_.size());
    for (uint32_t s = 0; s < tracks_n + max_buses_; ++s) strip_lag_[s] = 0;
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        if (node.kind != NodeKind::InsertChain) continue;
        if (node.strip == ChainStrip::Track && node.track < plan.track_count) {
            const uint32_t e = plan.tracks[node.track].engine_track;
            if (e < tracks_n) strip_lag_[e] = chain_lag(plan, node);
        } else if (node.strip == ChainStrip::Bus && node.track < max_buses_) {
            strip_lag_[tracks_n + node.track] = chain_lag(plan, node);
        }
    }
}

int64_t Session::strip_callback_frame(uint32_t strip) const noexcept SONORA_RT {
    const auto t = static_cast<int64_t>(auto_start_);
    // The callback's first frame: lane_frame()'s block_done_ term is 0 here.
    const bool wrapped = auto_wrapped_ || auto_start_ >= loop_to_;
    const uint32_t lag = strip < tracks_.size() + max_buses_ ? strip_lag_[strip] : 0;
    return lagged_frame(t, lag, auto_rolling_, wrapped);
}

void Session::track_mute_lanes(const PlaybackPlan& plan, bool rolling,
                               uint64_t playhead) noexcept SONORA_RT {
    // The frame automation_targets() starts the callback's lanes at; it has
    // not run yet, so whether the roll has wrapped is foreseen as it will
    // find it: kept only on a roll that carries on under the same loop.
    const auto start = static_cast<int64_t>(rolling ? loop_frame(playhead, 0) : playhead);
    const bool carries_on = rolling && static_cast<uint64_t>(start) == auto_next_ &&
                            loop_from_ == auto_loop_from_ && loop_to_ == auto_loop_to_;
    const bool wrapped = (carries_on && auto_wrapped_) || static_cast<uint64_t>(start) >= loop_to_;
    for (uint32_t pi = 0; pi < plan.track_count; ++pi) {
        const PlanTrack& pt = plan.tracks[pi];
        const uint32_t e = pt.engine_track;
        if (e >= tracks_.size() || pt.auto_count[kAutoMute] == 0) continue;
        const TrackMixView v = mix_view(plan, e);
        if (v.automation == Track::Automation::Off) continue;
        // The lane is the mute in every other mode, as Pro Tools' mute
        // automation is: it mutes and unmutes the strip; a solo elsewhere
        // still cuts it. The change goes through the fader's crossfade, so
        // a step is declicked over the callback.
        // Its chain's lag behind, as its fader reads its volume lane.
        const int64_t t = lagged_frame(start, strip_lag_[e], rolling, wrapped);
        const bool muted = auto_lane_value(plan.auto_points + pt.auto_first[kAutoMute],
                                           pt.auto_count[kAutoMute], t) >= 0.5f;
        const bool solo_cut = mix_any_solo_ && !v.solo && !v.solo_safe && feeds_track_[e] == 0;
        const bool open = !(muted || solo_cut);
        track_open_[e] = open ? 1.0f : 0.0f;
        const float g = open ? v.gain * v.vca * strip_dry_[e] : 0.0f;
        float l = 0.0f;
        float r = 0.0f;
        track_pan_gains(e, v.pan, plan.pan_exponent, l, r);
        track_target_[2 * e] = g * l;
        track_target_[2 * e + 1] = g * r;
    }
}

void Session::strip_targets(const PlaybackPlan& plan) noexcept SONORA_RT {
    float* const db = strips_->fader_db();
    for (uint32_t b = 0; b < max_buses_; ++b) {
        db[b] = auto_db_of_gain(aux_[b].gain.load(std::memory_order_relaxed));
    }
    db[strips_->master()] = auto_db_of_gain(bus_target_);
    StripAutomation::Callback cb;
    cb.rolling = auto_rolling_;
    cb.jumped = auto_jumped_;
    cb.start = static_cast<int64_t>(auto_start_);
    cb.frames = play_until_;
    cb.loop_from = loop_from_;
    cb.loop_to = loop_to_;
    cb.pass = auto_pass_;
    cb.epoch = auto_pass_epoch_;
    strips_->begin(plan, cb, *auto_writes_, auto_write_overruns_);
    // The Master has no pan or mute: its static part is unity.
    strips_->set_static(strips_->master(), 1.0f, 1.0f);
}

void Session::send_lane_values(const PlaybackPlan& plan, uint32_t k, uint32_t strip, bool follow,
                               float& level, float& pan) noexcept SONORA_RT {
    if (plan.send_lane_count == 0) return;
    const auto tracks_n = static_cast<uint32_t>(tracks_.size());
    const bool on = strip < tracks_n
                        ? mix_view(plan, strip).automation != Track::Automation::Off
                        : strips_->mode(strip - tracks_n) != StripAutomation::kOff;
    strips_->send_values(plan, k, on, follow, level, pan, strip_callback_frame(strip));
}

bool Session::strip_fader(const PlaybackPlan& plan, uint32_t s, const float* in0, const float* in1,
                          float* out0, float* out1, uint32_t n, uint64_t from, uint32_t lag,
                          float l0, float r0, float& end_l, float& end_r) noexcept SONORA_RT {
    if (!strips_->volume_on(s)) return false;
    StripAutomation::Run run;
    run.t = lane_frame(from, lag);
    run.rolling = auto_rolling_;
    run.loop_a = static_cast<int64_t>(loop_from_);
    run.loop_b = static_cast<int64_t>(loop_to_);
    run.done = block_done_;
    run.block = block_frames_;
    strips_->apply(plan, s, run, in0, in1, out0, out1, n, l0, r0, end_l, end_r);
    return true;
}

}  // namespace sonora

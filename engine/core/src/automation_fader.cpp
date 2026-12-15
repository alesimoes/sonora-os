// SPDX-License-Identifier: GPL-3.0-or-later
//
// A track's automated fader on the audio thread (ADR-0027 §2): the lane
// grid, the per-frame gains it gives and the frame a lane is read at. Kept
// out of automation_apply.cpp, which holds which lanes play and the writes.
#include <cstdint>

#include "automation_gain.h"
#include "sonora/session.h"

namespace sonora {

const Session::LaneGrid& Session::lane_grid(const PlaybackPlan& plan, const PlanTrack& pt,
                                            uint32_t e, int64_t t,
                                            uint8_t want) noexcept SONORA_RT {
    const auto cell = static_cast<uint64_t>(t / kAutoGridFrames) & (lane_grid_slots_ - 1);
    LaneGrid& g = lane_grid_[static_cast<std::size_t>(e) * lane_grid_slots_ + cell];
    const auto row = static_cast<uint32_t>(&pt - plan.tracks);
    if (g.stamp != mix_stamp_ || g.t != t || g.row != row) {
        g.stamp = mix_stamp_;
        g.t = t;
        g.row = row;
        g.have = 0;
    }
    const auto missing = static_cast<uint8_t>(want & ~g.have);
    if ((missing & (1u << kAutoVolume)) != 0) {
        g.gain = lane_gain(lane_param(plan, pt, e, kAutoVolume, t));
    }
    if ((missing & (1u << kAutoPan)) != 0) {
        track_pan_gains(e, lane_param(plan, pt, e, kAutoPan, t), plan.pan_exponent, g.pan_l,
                  g.pan_r);
    }
    g.have = static_cast<uint8_t>(g.have | missing);
    return g;
}

void Session::auto_gains(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, int64_t t,
                         float& l, float& r) noexcept SONORA_RT {
    if (fresh_lanes_) {
        auto_gains_fresh(plan, pt, e, t, l, r);
        return;
    }
    constexpr unsigned kLanes = (1u << kAutoVolume) | (1u << kAutoPan);
    const auto flags = static_cast<uint8_t>(track_auto_[e] & kLanes);
    const LaneGrid& g = lane_grid(plan, pt, e, t, flags);
    const float level = (flags & (1u << kAutoVolume)) != 0 ? g.gain : auto_level_[e];
    if ((flags & (1u << kAutoPan)) != 0) {
        l = g.pan_l;
        r = g.pan_r;
    } else {
        track_pan_gains(e, auto_pan_[e], plan.pan_exponent, l, r);
    }
    l *= level;
    r *= level;
}

void Session::auto_gains_fresh(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e,
                               int64_t t, float& l, float& r) const noexcept SONORA_RT {
    const uint8_t flags = track_auto_[e];
    float level = auto_level_[e];
    float pan = auto_pan_[e];
    if ((flags & (1u << kAutoVolume)) != 0) {
        level = lane_gain(lane_param(plan, pt, e, kAutoVolume, t));
    }
    if ((flags & (1u << kAutoPan)) != 0) pan = lane_param(plan, pt, e, kAutoPan, t);
    // The pan law as the static fader takes it, so a flat lane plays what
    // the same fader would.
    track_pan_gains(e, pan, plan.pan_exponent, l, r);
    l *= level;
    r *= level;
}

void Session::apply_track_fader(const PlaybackPlan& plan, const PlanTrack& pt, bool stereo,
                                const float* const in[2], float* const out[2], uint32_t n,
                                uint64_t from, uint32_t lag) noexcept SONORA_RT {
    const uint32_t e = pt.engine_track;
    if (track_auto_[e] == 0) {
        apply_fader(e, stereo, in, out, n);
        return;
    }
    const auto loop_a = static_cast<int64_t>(loop_from_);
    const auto loop_b = static_cast<int64_t>(loop_to_);
    const bool looping = loop_b > loop_a;
    int64_t t = lane_frame(from, lag);
    const bool ramp = track_ramp_[e] != 0;
    const float open = track_open_[e] * track_vca_[e];
    const float inv_block = 1.0f / static_cast<float>(block_frames_);
    const float l0 = track_gain_[2 * e];
    const float r0 = track_gain_[2 * e + 1];
    const float* right_in = stereo ? in[1] : in[0];
    constexpr float kInvGrid = 1.0f / static_cast<float>(kAutoGridFrames);
    int64_t grid = -1;
    float c0l = 0.0f;
    float c0r = 0.0f;
    float c1l = 0.0f;
    float c1r = 0.0f;
    float tl = 0.0f;
    float tr = 0.0f;
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t g0 = t - t % kAutoGridFrames;
        if (g0 != grid) {
            // The same function of the same frame, so reusing the far end
            // gives the bits a fresh evaluation would.
            if (g0 == grid + kAutoGridFrames) {
                c0l = c1l;
                c0r = c1r;
            } else {
                auto_gains(plan, pt, e, g0, c0l, c0r);
            }
            auto_gains(plan, pt, e, g0 + kAutoGridFrames, c1l, c1r);
            grid = g0;
        }
        const float x = static_cast<float>(t - g0) * kInvGrid;
        tl = open * (c0l + (c1l - c0l) * x);
        tr = open * (c0r + (c1r - c0r) * x);
        float gl = tl;
        float gr = tr;
        if (ramp) {
            const float a = static_cast<float>(block_done_ + i + 1) * inv_block;
            gl = l0 + (tl - l0) * a;
            gr = r0 + (tr - r0) * a;
        }
        out[0][i] = in[0][i] * gl;
        out[1][i] = right_in[i] * gr;
        if (auto_rolling_ && ++t == loop_b && looping) t = loop_a;
    }
    // Where the next callback's crossfade, if any, starts from.
    if (n != 0 && block_done_ + n == block_frames_) {
        track_target_[2 * e] = tl;
        track_target_[2 * e + 1] = tr;
    }
}

int64_t Session::lane_frame(uint64_t from, uint32_t lag) const noexcept SONORA_RT {
    // Stopped, every frame takes the lane at the playhead.
    const auto t = static_cast<int64_t>(auto_rolling_ ? from : auto_start_);
    // Wrapped in an earlier callback, or earlier in this one.
    const bool wrapped = auto_wrapped_ || auto_start_ + block_done_ >= loop_to_;
    return lagged_frame(t, lag, auto_rolling_, wrapped);
}

int64_t Session::lagged_frame(int64_t t, uint32_t lag, bool rolling,
                              bool wrapped) const noexcept SONORA_RT {
    const auto l = static_cast<int64_t>(lag);
    if (l == 0) return t;
    const auto loop_a = static_cast<int64_t>(loop_from_);
    const auto loop_b = static_cast<int64_t>(loop_to_);
    if (rolling && loop_b > loop_a && wrapped && t >= loop_a && t < loop_b) {
        // Back across the wrap: what plays L frames after A came from the
        // end of the loop.
        const int64_t len = loop_b - loop_a;
        int64_t x = (t - loop_a - l) % len;
        if (x < 0) x += len;
        return loop_a + x;
    }
    // The first pass from the loop start: those frames were taken in
    // before A, so they play the lane before A, not the loop end's.
    return t > l ? t - l : 0;
}

float Session::fader_db(const PlaybackPlan&, uint32_t e) const noexcept SONORA_RT {
    // Loaded with track_level_ from the same mix_view(), never re-read: a
    // mix publish between the two would be saved into the lane.
    return track_static_db_[e];
}

float Session::static_param(const PlaybackPlan& plan, uint32_t e,
                            uint32_t p) const noexcept SONORA_RT {
    // A volume with no lane returns to no offset: the track at its fader.
    if (p != kAutoPan) return 0.0f;
    const Track& t = *tracks_[e];
    if (plan.mix_serial != 0 && e < plan.track_mix_count && t.mix_serial() != plan.mix_serial) {
        return plan.track_mix[e].pan;
    }
    return t.static_pan();
}

}  // namespace sonora

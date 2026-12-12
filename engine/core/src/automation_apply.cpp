// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track automation on the audio thread (ADR-0027 §2, §3, §8): which lanes
// play, the live values a pass writes, and the per-frame gains they give.
// Kept out of session.cpp, which is far past the size the code-structure
// rule allows.
#include <cstdint>
#include <cstring>

#include "sonora/session.h"

namespace sonora {

namespace {

constexpr auto kVolumeBit = static_cast<uint8_t>(1u << kAutoVolume);
constexpr auto kPanBit = static_cast<uint8_t>(1u << kAutoPan);
constexpr auto kLaneBits = static_cast<uint8_t>(kVolumeBit | kPanBit);

bool is_trim_mode(Track::Automation m) {
    return m == Track::Automation::Trim || m == Track::Automation::WriteTrim;
}

// The modes whose fader ride is a write: under them the base is the stored
// static, not the atomic the ride moves (ADR-0373 §7).
bool writes_rides(Track::Automation m) {
    return m != Track::Automation::Off && m != Track::Automation::Read;
}

// A volume lane's level as a gain: the floor is silence, not -144 dB of
// signal (ADR-0373 §6).
float lane_gain(float db) noexcept SONORA_RT {
    return db > kAutoMinGainDb ? auto_gain_of_db(db) : 0.0f;
}

}  // namespace

const PlanTrack* Session::plan_track_of(const PlaybackPlan& plan,
                                        uint32_t e) const noexcept SONORA_RT {
    // The builder lays out one row per engine track, in engine order.
    if (e < plan.track_count && plan.tracks[e].engine_track == e) return &plan.tracks[e];
    return nullptr;
}

float Session::lane_offset(const PlaybackPlan& plan, const PlanTrack* pt, uint32_t e,
                           int64_t t) const noexcept SONORA_RT {
    const std::size_t k = static_cast<std::size_t>(e) * kAutoParams + kAutoVolume;
    if (pt == nullptr) return 0.0f;
    if (pt->auto_count[kAutoVolume] == 0 && return_at_[k] == kNoReturn) return 0.0f;
    return lane_or_return(plan, *pt, k, kAutoVolume, t);
}

void Session::automation_targets(const PlaybackPlan& plan, bool rolling,
                                 uint64_t playhead) noexcept SONORA_RT {
    const uint64_t start = rolling ? loop_frame(playhead, 0) : playhead;
    const bool new_plan = auto_new_plan_;
    const bool jumped = new_plan || start != auto_next_;
    const bool roll_began = rolling && !auto_rolling_;
    auto_new_plan_ = false;
    // A new plan leaves the audio where it was: only a stop, a jump or a
    // new loop makes the frames behind A the timeline's again.
    if (!rolling || start != auto_next_ || loop_from_ != auto_loop_from_ ||
        loop_to_ != auto_loop_to_) {
        auto_wrapped_ = false;
    }
    auto_loop_from_ = loop_from_;
    auto_loop_to_ = loop_to_;
    auto_start_ = start;
    auto_rolling_ = rolling;
    std::memset(track_auto_.get(), 0, tracks_.size());
    std::memcpy(auto_vol_last_.get(), auto_vol_.get(), tracks_.size());
    std::memset(auto_vol_.get(), 0, tracks_.size());
    const auto s = static_cast<int64_t>(start);
    // Every engine track, not only those with audio in the plan: a pass
    // writes an empty track's lanes as well.
    for (uint32_t e = 0; e < tracks_.size(); ++e) {
        auto_live_last_[e] = auto_live_[e];
        const TrackMixView view = mix_view(plan, e);
        const Track::Automation mode = view.automation;
        // What plays its live value instead of its lane (ADR-0027 §3):
        // Touch and Trim while held, Latch from a touch until the roll
        // stops, Write and WriteTrim always. Stopped, a Latch touch holds
        // only while held.
        const bool trim_mode = is_trim_mode(mode);
        const auto held = static_cast<uint8_t>(view.touched & kLaneBits);
        uint8_t live = 0;
        if (mode == Track::Automation::Latch && rolling) {
            auto_latched_[e] = static_cast<uint8_t>(auto_latched_[e] | held);
        } else {
            auto_latched_[e] = 0;
        }
        if (mode == Track::Automation::Touch || mode == Track::Automation::Trim) live = held;
        if (mode == Track::Automation::Latch) live = static_cast<uint8_t>(held | auto_latched_[e]);
        if (mode == Track::Automation::Write || mode == Track::Automation::WriteTrim) {
            live = kLaneBits;
        }
        // A stored fader at its floor is silence in every mode (ADR-0373
        // §6): a movement measured from -inf is no offset, so none is
        // played or written.
        if (writes_rides(mode) && !(fader_db(plan, e) > kAutoMinGainDb)) {
            live = static_cast<uint8_t>(live & ~kVolumeBit);
        }
        auto_live_[e] = live;
        const PlanTrack* pt = plan_track_of(plan, e);
        // A held fader writes the offset it found plus how far it moved
        // (ADR-0373 §7): found where the hold began, or where a Write pass
        // began rolling, so a touch that does not move writes no change.
        const bool vol_live = (live & kVolumeBit) != 0;
        if (vol_live && ((auto_live_last_[e] & kVolumeBit) == 0 || roll_began)) {
            held_from_[e] = lane_offset(plan, pt, e, s);
        }
        live_delta_[e] = vol_live ? auto_db_of_gain(track_level_[e]) - fader_db(plan, e) : 0.0f;
        // Stamped before a lane overwrites track_level_ and track_pan_,
        // which still hold the static, live values.
        if (rolling && live != 0) stamp_writes(plan, pt, e, live, start, trim_mode);
        for (uint32_t p = 0; p < kAutoParams; ++p) {
            const uint8_t bit = static_cast<uint8_t>(1u << p);
            int64_t& at = return_at_[e * kAutoParams + p];
            // A new plan ends the return (ADR-0131 §4): its static may have
            // moved under it, and `jumped` ramps the track to its target over
            // this callback.
            if (!rolling || new_plan || (live & bit) != 0 || start != auto_next_ ||
                (at != kNoReturn && (s < at || s >= at + touch_return_frames_))) {
                at = kNoReturn;
            }
            const std::size_t k = static_cast<std::size_t>(e) * kAutoParams + p;
            if ((live & bit) != 0) live_value_[k] = live_param(plan, pt, e, p, trim_mode, s);
            const bool released =
                rolling && !unlatch_quiet_ &&
                (mode == Track::Automation::Touch || mode == Track::Automation::Trim) &&
                (auto_live_last_[e] & bit) != 0 && (live & bit) == 0;
            if (!released) continue;
            // What the last live callback played: the release may arrive
            // with the static already back in the atomic, and the return
            // starts where the audio was.
            const float heard = live_value_[k];
            // The write marks the release whether or not a lane plays it
            // back: the pass then knows the run ended there by a release.
            AutomationWrite w{};
            w.pass = auto_pass_;
            w.epoch = auto_pass_epoch_;
            w.track_id = auto_owner_[e];
            w.frame = start;
            w.track = e;
            w.param = static_cast<uint8_t>(p);
            w.value = heard;
            push_write(w);
            // lane_param() is its one reader, on a lane or, with none, on
            // the static value (return_to_). Both are in the lane's unit.
            at = s;
            return_from_[k] = heard;
        }
    }
    for (uint32_t pi = 0; pi < plan.track_count; ++pi) {
        const PlanTrack& pt = plan.tracks[pi];
        const uint32_t e = pt.engine_track;
        if (e >= tracks_.size()) continue;
        const uint8_t live = auto_live_[e];
        const Track::Automation mode = mix_view(plan, e).automation;
        if (mode == Track::Automation::Off) continue;
        uint8_t flags = 0;
        if (pt.auto_count[kAutoVolume] != 0) flags |= kVolumeBit;
        if (pt.auto_count[kAutoPan] != 0) flags |= kPanBit;
        // A Touch released with no lane glides to the static value
        // (ADR-0027 §8), on the lane path so that it is the same function
        // of the frame as the return the writer writes. The static is read
        // each callback, so an edit mid-return moves its end.
        bool return_moved = false;
        for (uint32_t p = 0; p < kAutoParams; ++p) {
            const std::size_t k = static_cast<std::size_t>(e) * kAutoParams + p;
            if (pt.auto_count[p] != 0 || return_at_[k] == kNoReturn) continue;
            const float fixed = static_param(plan, e, p);
            const auto bit = static_cast<uint8_t>(1u << p);
            return_moved = return_moved || ((track_auto_last_[e] & bit) != 0 && fixed != return_to_[k]);
            return_to_[k] = fixed;
            flags = static_cast<uint8_t>(flags | bit);
        }
        // A live pan plays the atomic as a static pan does; a live volume
        // stays on the lane path, as the base plus the offset it writes
        // (ADR-0373 §7).
        flags = static_cast<uint8_t>(flags & ~(live & kPanBit));
        const bool vol_live = (live & kVolumeBit) != 0;
        if (vol_live) flags = static_cast<uint8_t>(flags | kVolumeBit);
        if (flags == 0) continue;
        const uint8_t vol = vol_live ? (is_trim_mode(mode) ? kVolTrim : kVolHeld)
                                     : ((flags & kVolumeBit) != 0 ? kVolLane : kVolNone);
        track_auto_[e] = flags;
        auto_vol_[e] = vol;
        // The fader is the base under the lane in every mode: heard as it
        // moves in Read, the stored static where a ride writes instead.
        const float base =
            writes_rides(mode) ? fader_db(plan, e) : auto_db_of_gain(track_level_[e]);
        const bool base_moved = auto_vol_last_[e] != kVolNone && base != auto_base_db_[e];
        auto_base_db_[e] = base;
        const bool delta_moved =
            vol_live && auto_vol_last_[e] == vol && live_delta_[e] != auto_delta_db_[e];
        auto_delta_db_[e] = live_delta_[e];
        // A parameter the lanes leave static ramps when it moves, as a
        // static fader does. Last callback's values are still here, and a
        // track that was not automated with these flags then ramps on the
        // flags alone.
        const bool static_moved =
            ((flags & kVolumeBit) == 0 && track_level_[e] != auto_level_[e]) ||
            ((flags & kPanBit) == 0 && track_pan_[e] != auto_pan_[e]);
        auto_level_[e] = track_level_[e];
        auto_pan_[e] = track_pan_[e];
        // A moved track starts at its lane, as a static fader starts at its
        // target (ADR-0023 §4).
        track_ramp_[e] = snap_row_[e] == 0 &&
                         (jumped || static_moved || base_moved || return_moved || delta_moved ||
                          flags != track_auto_last_[e] || vol != auto_vol_last_[e] ||
                          track_open_[e] * track_vca_[e] != track_open_last_[e]);
        if ((flags & kVolumeBit) != 0) {
            track_level_[e] = lane_gain(lane_param(plan, pt, e, kAutoVolume, s));
        }
        if ((flags & kPanBit) != 0) track_pan_[e] = lane_param(plan, pt, e, kAutoPan, s);
    }
}

float Session::lane_param(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, uint32_t p,
                          int64_t t) const noexcept SONORA_RT {
    ++lane_evals_;
    const std::size_t row = static_cast<std::size_t>(e) * kAutoParams;
    if (p != kAutoVolume) return lane_or_return(plan, pt, row + p, p, t);
    // The fader plus the lane's offset (ADR-0373): constant over the
    // callback when held, a function of t on a lane, so the sum is still one
    // function of t for the grid and the block cuts.
    float offset = 0.0f;
    switch (auto_vol_[e]) {
        case kVolHeld: offset = held_from_[e] + auto_delta_db_[e]; break;
        case kVolTrim: offset = lane_offset(plan, &pt, e, t) + auto_delta_db_[e]; break;
        default: offset = lane_or_return(plan, pt, row + kAutoVolume, kAutoVolume, t); break;
    }
    // A fader at its floor is silence whatever the offset (ADR-0373 §6).
    if (!(auto_base_db_[e] > kAutoMinGainDb)) return kAutoMinGainDb;
    return auto_base_db_[e] + offset;
}

float Session::lane_or_return(const PlaybackPlan& plan, const PlanTrack& pt, std::size_t k,
                              uint32_t p, int64_t t) const noexcept SONORA_RT {
    // No lane: only a return reaches here (automation_targets()), toward
    // the static value.
    const float lane = pt.auto_count[p] != 0
                           ? auto_lane_value(plan.auto_points + pt.auto_first[p], pt.auto_count[p], t)
                           : return_to_[k];
    const int64_t at = return_at_[k];
    if (at == kNoReturn || t < at - kAutoGridFrames || t >= at + touch_return_frames_) return lane;
    // The grid point before the release: the frames between it and the
    // next interpolate from the value released, not from the lane.
    if (t < at) return return_from_[k];
    // A function of t alone, as the lane is, so the grid and the block cuts
    // play it as they play the lane.
    const float x = static_cast<float>(t - at) / static_cast<float>(touch_return_frames_);
    return return_from_[k] + (lane - return_from_[k]) * x;
}

float Session::live_param(const PlaybackPlan& plan, const PlanTrack* pt, uint32_t e, uint32_t p,
                          bool trim, int64_t t) const noexcept SONORA_RT {
    if (p == kAutoPan) return track_pan_[e];
    const float from = trim ? lane_offset(plan, pt, e, t) : held_from_[e];
    const float offset = from + live_delta_[e];
    return offset < kAutoMinOffsetDb ? kAutoMinOffsetDb
                                     : (offset > kAutoMaxOffsetDb ? kAutoMaxOffsetDb : offset);
}

void Session::push_write(const AutomationWrite& w) noexcept SONORA_RT {
    if (auto_writes_->write(&w, 1) != 1) {
        auto_write_overruns_.fetch_add(1, std::memory_order_relaxed);
    }
}

void Session::stamp_writes(const PlaybackPlan& plan, const PlanTrack* pt, uint32_t e,
                           uint8_t bits, uint64_t start, bool trim) noexcept SONORA_RT {
    const bool looping = loop_to_ > loop_from_;
    for (uint32_t p = 0; p < kAutoParams; ++p) {
        if ((bits & (1u << p)) == 0) continue;
        AutomationWrite w{};
        w.pass = auto_pass_;
        w.epoch = auto_pass_epoch_;
        w.track_id = auto_owner_[e];
        w.track = e;
        // Trim adds the fader's movement to whatever the lane holds under
        // the span (ADR-0373 §7): the writer sums it with the old lane.
        const bool adds = trim && p == kAutoVolume;
        w.param = adds ? kWriteVolumeAdd : static_cast<uint8_t>(p);
        w.value = adds ? live_delta_[e]
                       : live_param(plan, pt, e, p, false, static_cast<int64_t>(start));
        uint64_t at = start;
        uint32_t left = play_until_;
        // A loop shorter than the block would wrap many times over the same
        // frames; the first wraps already say all of it.
        for (int span_no = 0; left > 0 && span_no < 4; ++span_no) {
            uint32_t span = left;
            const bool wraps = looping && at < loop_to_ && at + span > loop_to_;
            if (wraps) span = static_cast<uint32_t>(loop_to_ - at);
            w.frame = at;
            w.frames = span;
            push_write(w);
            left -= span;
            at = wraps ? loop_from_ : at + span;
        }
    }
}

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
    const auto l = static_cast<int64_t>(lag);
    if (l == 0) return t;
    const auto loop_a = static_cast<int64_t>(loop_from_);
    const auto loop_b = static_cast<int64_t>(loop_to_);
    // Wrapped in an earlier callback, or earlier in this one.
    const bool wrapped = auto_wrapped_ || auto_start_ + block_done_ >= loop_to_;
    if (auto_rolling_ && loop_b > loop_a && wrapped && t >= loop_a && t < loop_b) {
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

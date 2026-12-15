// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/strip_automation.h"

#include <cassert>

#include "automation_gain.h"
#include "sonora/plan_strip_lanes.h"
#include "sonora/track.h"

namespace sonora {

static_assert(StripAutomation::kOff == static_cast<uint8_t>(Track::Automation::Off) &&
                  StripAutomation::kRead == static_cast<uint8_t>(Track::Automation::Read) &&
                  StripAutomation::kTouch == static_cast<uint8_t>(Track::Automation::Touch) &&
                  StripAutomation::kLatch == static_cast<uint8_t>(Track::Automation::Latch) &&
                  StripAutomation::kWrite == static_cast<uint8_t>(Track::Automation::Write),
              "the control thread sets a strip's mode as a track's");

namespace {

// Engine strip s's row in the plan: a bus at its index, the Master at the
// plan's last row whatever bus capacity the plan was built for.
const PlanStrip* plan_strip(const PlaybackPlan& plan, uint32_t s, uint32_t master) noexcept SONORA_RT {
    if (plan.strip_count == 0) return nullptr;
    if (s == master) return &plan.strips[plan.strip_count - 1];
    return s + 1 < plan.strip_count ? &plan.strips[s] : nullptr;
}

float clamp_offset(float db) noexcept SONORA_RT {
    return db < kAutoMinOffsetDb ? kAutoMinOffsetDb : (db > kAutoMaxOffsetDb ? kAutoMaxOffsetDb : db);
}

}  // namespace

StripAutomation::StripAutomation(uint32_t max_buses, uint32_t send_states)
    : strips_(max_buses + 1), send_states_(send_states) {
    const std::size_t n = strips_;
    mode_.reset(new std::atomic<uint8_t>[n]);
    touched_.reset(new std::atomic<uint8_t>[n]);
    for (std::size_t s = 0; s < n; ++s) {
        mode_[s].store(kRead, std::memory_order_relaxed);
        touched_[s].store(0, std::memory_order_relaxed);
    }
    live_.reset(new uint8_t[n]());
    live_last_.reset(new uint8_t[n]());
    latched_.reset(new uint8_t[n]());
    vol_on_.reset(new uint8_t[n]());
    vol_on_last_.reset(new uint8_t[n]());
    ramp_.reset(new uint8_t[n]());
    mode_now_.reset(new uint8_t[n]());
    base_db_.reset(new float[n]());
    base_last_.reset(new float[n]());
    held_from_.reset(new float[n]());
    fader0_.reset(new float[n]());
    ride_db_.reset(new float[n]());
    fader_db_.reset(new float[n]());
    static_l_.reset(new float[n]());
    static_r_.reset(new float[n]());
    send_level_.reset(new uint32_t[static_cast<std::size_t>(send_states_) + 1]);
    send_pan_.reset(new uint32_t[static_cast<std::size_t>(send_states_) + 1]);
    for (std::size_t k = 0; k <= send_states_; ++k) {
        send_level_[k] = kNoLane;
        send_pan_[k] = kNoLane;
    }
}

void StripAutomation::set_mode(uint32_t strip, uint8_t mode) noexcept {
    // A trim mode is the model's to refuse; one that reached here plays as
    // Read rather than as a write the strip cannot make.
    if (mode > kWrite) mode = kRead;
    if (strip < strips_) mode_[strip].store(mode, std::memory_order_relaxed);
}

uint8_t StripAutomation::mode(uint32_t strip) const noexcept {
    return strip < strips_ ? mode_[strip].load(std::memory_order_relaxed) : kOff;
}

void StripAutomation::set_touched(uint32_t strip, bool held) noexcept {
    if (strip < strips_) touched_[strip].store(held ? 1 : 0, std::memory_order_relaxed);
}

void StripAutomation::forget_latches() noexcept SONORA_RT {
    for (uint32_t s = 0; s < strips_; ++s) latched_[s] = 0;
}

bool StripAutomation::lane(const PlaybackPlan& plan, uint32_t s, uint32_t p, int64_t t,
                           float& v) const noexcept SONORA_RT {
    const PlanStrip* ps = plan_strip(plan, s, master());
    if (ps == nullptr || ps->count[p] == 0) return false;
    v = auto_lane_value(plan.auto_points + ps->first[p], ps->count[p], t);
    return true;
}

void StripAutomation::begin(const PlaybackPlan& plan, const Callback& cb,
                            RingBuffer<AutomationWrite>& rides,
                            std::atomic<uint64_t>& overruns) noexcept SONORA_RT {
    if (plan.epoch != indexed_epoch_) index_sends(plan);
    const bool roll_began = cb.rolling && !rolling_last_;
    for (uint32_t s = 0; s < strips_; ++s) {
        const uint8_t mode = mode_[s].load(std::memory_order_relaxed);
        mode_now_[s] = mode;
        const bool held = touched_[s].load(std::memory_order_relaxed) != 0;
        latched_[s] = mode == kLatch && cb.rolling && (held || latched_[s] != 0) ? 1 : 0;
        bool live = (mode == kTouch && held) || (mode == kLatch && (held || latched_[s] != 0)) ||
                    (mode == kWrite && cb.rolling);
        const float fader = fader_db_[s];
        // A fader at its floor is silence in every mode (ADR-0373 §6): a
        // movement measured from -inf is no offset, so none is written.
        if (!(fader > kAutoMinGainDb)) live = false;
        const PlanStrip* ps = plan_strip(plan, s, master());
        if (live && (live_[s] == 0 || roll_began)) {
            float from = 0.0f;
            held_from_[s] = lane(plan, s, kStripVolume, cb.start, from) ? from : 0.0f;
            fader0_[s] = fader;
        }
        live_last_[s] = live_[s];
        live_[s] = live ? 1 : 0;
        // The offset the ride plays and writes: where the lane was at the
        // touch plus how far the fader moved since (ADR-0373 §7), heard on
        // the fader as it was at the touch.
        ride_db_[s] = live ? clamp_offset(held_from_[s] + fader - fader0_[s]) : 0.0f;
        const bool has_lane = ps != nullptr && ps->count[kStripVolume] != 0;
        vol_on_last_[s] = vol_on_[s];
        vol_on_[s] = mode != kOff && (live || has_lane) ? 1 : 0;
        base_last_[s] = base_db_[s];
        base_db_[s] = live ? fader0_[s] : fader;
        ramp_[s] = cb.jumped || vol_on_[s] != vol_on_last_[s] || base_db_[s] != base_last_[s] ||
                           live || live_last_[s] != live_[s]
                       ? 1
                       : 0;
        if (cb.rolling && live && ps != nullptr) {
            write_ride(cb, s, ps->key, ride_db_[s], rides, overruns);
        }
    }
    rolling_last_ = cb.rolling;
}

float StripAutomation::volume_gain(const PlaybackPlan& plan, uint32_t s,
                                   int64_t t) const noexcept SONORA_RT {
    if (s >= strips_ || !(base_db_[s] > kAutoMinGainDb)) return 0.0f;
    float offset = ride_db_[s];
    if (live_[s] == 0 && !lane(plan, s, kStripVolume, t, offset)) offset = 0.0f;
    return lane_gain(base_db_[s] + offset);
}

bool StripAutomation::mute(const PlaybackPlan& plan, uint32_t s, bool fixed,
                           int64_t t) const noexcept SONORA_RT {
    if (s >= strips_ || mode_now_[s] == kOff) return fixed;
    float v = 0.0f;
    return lane(plan, s, kStripMute, t, v) ? v >= 0.5f : fixed;
}

float StripAutomation::pan(const PlaybackPlan& plan, uint32_t s, float fixed,
                           int64_t t) const noexcept SONORA_RT {
    if (s >= strips_ || mode_now_[s] == kOff) return fixed;
    float v = 0.0f;
    if (!lane(plan, s, kStripPan, t, v)) return fixed;
    return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
}

void StripAutomation::set_static(uint32_t s, float l, float r) noexcept SONORA_RT {
    if (s >= strips_) return;
    if (l != static_l_[s] || r != static_r_[s]) ramp_[s] = 1;
    static_l_[s] = l;
    static_r_[s] = r;
}

void StripAutomation::index_sends(const PlaybackPlan& plan) noexcept SONORA_RT {
    indexed_epoch_ = plan.epoch;
    for (uint32_t k = 0; k <= send_states_; ++k) {
        send_level_[k] = kNoLane;
        send_pan_[k] = kNoLane;
    }
    for (uint32_t li = 0; li < plan.send_lane_count; ++li) {
        const PlanSendLane& l = plan.send_lanes[li];
        if (l.slot >= kStripSendSlots) continue;
        const uint64_t k = uint64_t{l.strip} * kStripSendSlots + l.slot;
        if (k >= send_states_) continue;
        if (l.param == kSendLaneLevel) send_level_[k] = li;
        if (l.param == kSendLanePan) send_pan_[k] = li;
    }
}

void StripAutomation::send_values(const PlaybackPlan& plan, uint32_t k, bool on, bool follow,
                                  float& level, float& pan, int64_t t) noexcept SONORA_RT {
    if (!on || k >= send_states_ || plan.epoch != indexed_epoch_) return;
    if (send_level_[k] != kNoLane) {
        const PlanSendLane& l = plan.send_lanes[send_level_[k]];
        level = lane_gain(auto_lane_value(plan.auto_points + l.first, l.count, t));
    }
    // A send that follows its strip's pan plays the strip's (ADR-0027 §9).
    if (!follow && send_pan_[k] != kNoLane) {
        const PlanSendLane& l = plan.send_lanes[send_pan_[k]];
        const float v = auto_lane_value(plan.auto_points + l.first, l.count, t);
        pan = v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
    }
}

void StripAutomation::apply(const PlaybackPlan& plan, uint32_t s, const Run& run, const float* in0,
                            const float* in1, float* out0, float* out1, uint32_t n, float l0,
                            float r0, float& end_l, float& end_r) const noexcept SONORA_RT {
    const bool rmp = ramp(s);
    const float l = s < strips_ ? static_l_[s] : 0.0f;
    const float r = s < strips_ ? static_r_[s] : 0.0f;
    // A callback is never empty; were one, the crossfade would divide by 0.
    assert(run.block > 0);
    const float inv_block = run.block > 0 ? 1.0f / static_cast<float>(run.block) : 1.0f;
    constexpr float kInvGrid = 1.0f / static_cast<float>(kAutoGridFrames);
    const bool looping = run.loop_b > run.loop_a;
    int64_t t = run.t;
    int64_t grid = -1;
    float c0 = 0.0f;
    float c1 = 0.0f;
    float tl = end_l;
    float tr = end_r;
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t g0 = t - t % kAutoGridFrames;
        if (g0 != grid) {
            // The same function of the same frame, so the far end of the
            // last cell is this cell's near end, bit for bit.
            c0 = g0 == grid + kAutoGridFrames ? c1 : volume_gain(plan, s, g0);
            c1 = volume_gain(plan, s, g0 + kAutoGridFrames);
            grid = g0;
        }
        const float x = static_cast<float>(t - g0) * kInvGrid;
        const float g = c0 + (c1 - c0) * x;
        tl = l * g;
        tr = r * g;
        float gl = tl;
        float gr = tr;
        if (rmp) {
            const float a = static_cast<float>(run.done + i + 1) * inv_block;
            gl = l0 + (tl - l0) * a;
            gr = r0 + (tr - r0) * a;
        }
        out0[i] = in0[i] * gl;
        out1[i] = in1[i] * gr;
        if (run.rolling && ++t == run.loop_b && looping) t = run.loop_a;
    }
    end_l = tl;
    end_r = tr;
}

void StripAutomation::write_ride(const Callback& cb, uint32_t s, uint64_t key, float value,
                                 RingBuffer<AutomationWrite>& rides,
                                 std::atomic<uint64_t>& overruns) const noexcept SONORA_RT {
    AutomationWrite w{};
    w.pass = cb.pass;
    w.epoch = cb.epoch;
    w.track_id = key;
    w.track = s;
    w.param = static_cast<uint8_t>(kWriteStripFlag | kStripVolume);
    w.value = value;
    const bool looping = cb.loop_to > cb.loop_from;
    auto at = static_cast<uint64_t>(cb.start);
    uint64_t left = cb.frames;
    // A loop shorter than the block would wrap many times over the same
    // frames; the first wraps already say all of it.
    for (int span_no = 0; left > 0 && span_no < 4; ++span_no) {
        uint64_t span = left;
        const bool wraps = looping && at < cb.loop_to && at + span > cb.loop_to;
        if (wraps) span = cb.loop_to - at;
        w.frame = at;
        w.frames = static_cast<uint32_t>(span);
        if (rides.write(&w, 1) != 1) overruns.fetch_add(1, std::memory_order_relaxed);
        left -= span;
        at = wraps ? cb.loop_from : at + span;
    }
}

}  // namespace sonora

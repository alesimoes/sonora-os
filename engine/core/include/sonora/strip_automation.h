// SPDX-License-Identifier: GPL-3.0-or-later
//
// The aux returns' and the Master's automation on the audio thread
// (ADR-0027 §10): which of their lanes play, the volume a strip plays at a
// frame, the mute and pan a callback starts with, the sends' lanes, and
// the rides a pass writes. Owned by Session, sized when it is created;
// nothing here allocates, locks or waits after the constructor.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include "sonora/automation_write.h"
#include "sonora/playback_plan.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora {

class StripAutomation {
public:
    // Track::Automation's values; a strip takes no trim mode.
    static constexpr uint8_t kOff = 0;
    static constexpr uint8_t kRead = 1;
    static constexpr uint8_t kTouch = 2;
    static constexpr uint8_t kLatch = 3;
    static constexpr uint8_t kWrite = 4;

    // `max_buses` returns and the Master (strip max_buses); `send_states`
    // send slots, as Session numbers them.
    StripAutomation(uint32_t max_buses, uint32_t send_states);

    uint32_t master() const { return strips_ - 1; }
    uint32_t strips() const { return strips_; }

    // Control thread.
    void set_mode(uint32_t strip, uint8_t mode) noexcept;
    uint8_t mode(uint32_t strip) const noexcept;
    void set_touched(uint32_t strip, bool held) noexcept;

    // A Load's (Session::forget_latches()): no strip stays latched into the
    // new document. Audio thread.
    void forget_latches() noexcept SONORA_RT;

    // What a callback hands begin().
    struct Callback {
        bool rolling = false;
        bool jumped = false;
        int64_t start = 0;        // the lanes' frame at the callback's start
        uint64_t frames = 0;      // the timeline frames it plays
        uint64_t loop_from = 0;
        uint64_t loop_to = 0;
        uint64_t pass = 0;        // AutomationWrite::pass and epoch
        uint64_t epoch = 0;
    };

    // Audio thread, once per callback before the mix, after the caller
    // has put each strip's fader in fader_db() as the callback found it.
    // Writes the rides of the strips that write into `rides`; a full ring
    // adds to `overruns` and never waits.
    float* fader_db() noexcept SONORA_RT { return fader_db_.get(); }
    void begin(const PlaybackPlan& plan, const Callback& cb, RingBuffer<AutomationWrite>& rides,
               std::atomic<uint64_t>& overruns) noexcept SONORA_RT;

    // Whether strip s plays its volume through volume_gain() this callback.
    bool volume_on(uint32_t s) const noexcept SONORA_RT { return s < strips_ && vol_on_[s] != 0; }
    // The strip's volume as a linear gain at lane frame t: its fader plus
    // the lane's offset (ADR-0373), or the ride's while it writes.
    float volume_gain(const PlaybackPlan& plan, uint32_t s, int64_t t) const noexcept SONORA_RT;
    // Whether the callback's volume must crossfade from what the last one
    // ended on: a jump, the lanes starting or stopping, the fader or the
    // strip's static part moving.
    bool ramp(uint32_t s) const noexcept SONORA_RT { return s < strips_ && ramp_[s] != 0; }
    // A bus's mute and pan as its lanes hold them at lane frame t, the
    // callback's start behind the bus's chain lag; the static values where
    // no lane plays.
    bool mute(const PlaybackPlan& plan, uint32_t s, bool fixed, int64_t t) const noexcept SONORA_RT;
    float pan(const PlaybackPlan& plan, uint32_t s, float fixed, int64_t t) const noexcept SONORA_RT;
    // The static part of a bus's coefficient (open x pan law), which a
    // change of crossfades. Called once a callback per bus, after begin().
    void set_static(uint32_t s, float l, float r) noexcept SONORA_RT;

    // A send's lanes at lane frame t, the callback's start behind its
    // strip's chain lag (send state k), `on` whether
    // its strip plays lanes: the level in dB replaces `level` (linear), the
    // pan replaces `pan` unless the send follows its strip's.
    void send_values(const PlaybackPlan& plan, uint32_t k, bool on, bool follow, float& level,
                     float& pan, int64_t t) noexcept SONORA_RT;

    // Scales in0/in1 into out0/out1 by the strip's volume at each frame
    // from lane frame `t` on the 32-frame grid (ADR-0027 §2), times the
    // static part (l, r); crossfades from (l0, r0) over the callback when
    // ramp(). Leaves the last coefficients in end_l/end_r.
    struct Run {
        int64_t t = 0;
        bool rolling = false;
        int64_t loop_a = 0;
        int64_t loop_b = 0;
        uint32_t done = 0;    // frames of the callback already played
        uint32_t block = 1;   // the callback's frames
    };
    void apply(const PlaybackPlan& plan, uint32_t s, const Run& run, const float* in0,
               const float* in1, float* out0, float* out1, uint32_t n, float l0, float r0,
               float& end_l, float& end_r) const noexcept SONORA_RT;

private:
    bool lane(const PlaybackPlan& plan, uint32_t s, uint32_t p, int64_t t,
              float& v) const noexcept SONORA_RT;
    void index_sends(const PlaybackPlan& plan) noexcept SONORA_RT;
    void write_ride(const Callback& cb, uint32_t s, uint64_t key, float value,
                    RingBuffer<AutomationWrite>& rides,
                    std::atomic<uint64_t>& overruns) const noexcept SONORA_RT;

    uint32_t strips_ = 0;
    uint32_t send_states_ = 0;
    std::unique_ptr<std::atomic<uint8_t>[]> mode_;
    std::unique_ptr<std::atomic<uint8_t>[]> touched_;
    // Audio thread only.
    std::unique_ptr<uint8_t[]> live_;        // the fader plays and writes instead of the lane
    std::unique_ptr<uint8_t[]> latched_;
    std::unique_ptr<uint8_t[]> vol_on_;
    std::unique_ptr<uint8_t[]> vol_on_last_;
    std::unique_ptr<uint8_t[]> ramp_;
    std::unique_ptr<uint8_t[]> mode_now_;    // the callback's one load
    std::unique_ptr<float[]> base_db_;       // the fader under the lane
    std::unique_ptr<float[]> base_last_;
    std::unique_ptr<float[]> held_from_;     // the lane's offset where the ride began
    std::unique_ptr<float[]> fader0_;        // the fader where the ride began
    std::unique_ptr<float[]> ride_db_;       // the offset a ride plays and writes
    std::unique_ptr<float[]> fader_db_;      // the callback's faders, in dB
    std::unique_ptr<uint8_t[]> live_last_;
    std::unique_ptr<float[]> static_l_;      // set_static()'s last values
    std::unique_ptr<float[]> static_r_;
    // Per send state, the plan's send lane for its level and its pan, or
    // kNoLane; rebuilt when the plan changes.
    static constexpr uint32_t kNoLane = 0xFFFFFFFFu;
    std::unique_ptr<uint32_t[]> send_level_;
    std::unique_ptr<uint32_t[]> send_pan_;
    uint64_t indexed_epoch_ = ~uint64_t{0};
    bool rolling_last_ = false;
};

}  // namespace sonora

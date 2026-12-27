// SPDX-License-Identifier: GPL-3.0-or-later
//
// Low latency monitoring (ADR-0394): a track that is hearing its input is
// heard straight from it, after its trim, filters and fader, instead of
// through its inserts, its buses, the Master's inserts and the compensation.
//
// The processing graph is unchanged but for one thing: such a track's fader
// passes on 1 - w of what it did, and this adds w of the direct signal to the
// monitor outputs. w follows how much of the track's source is its input
// (Session's monitor position, a punch's crossfade included) and the switch,
// so every change is a crossfade. Its sends still leave from the graph, late
// as they always were: a reverb is a reverb that much later.
//
// All audio thread but the switch. Sized once, by prepare().
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include "sonora/playback_plan.h"
#include "sonora/rt.h"

namespace sonora {

class DirectMonitor {
public:
    void prepare(uint32_t tracks, uint32_t nodes, uint32_t max_block);

    // Any thread.
    void set_on(bool on) { on_.store(on, std::memory_order_relaxed); }
    bool on() const { return on_.load(std::memory_order_relaxed); }

    // --- once a callback, in this order ---
    // `allowed` false holds it off whatever the switch: a real-time bounce
    // prints a monitored input with the mix, as it does without the switch.
    void begin(bool allowed) noexcept SONORA_RT;
    bool active() const noexcept SONORA_RT { return level_from_ > 0.0f || level_to_ > 0.0f; }
    // What the returns between each strip and the Master do to it:
    // `bus_gain` per engine bus. A track that does not reach the Master, a
    // headphone path's or a key bus's, is left to the graph, since adding it
    // to the monitor outputs would play it where it is not routed.
    void follow_paths(const PlaybackPlan& plan, uint32_t tracks, const float* bus_gain,
                      uint32_t buses) noexcept SONORA_RT;
    // Whether engine track `e` may be hearing its input this callback.
    void set_monitored(uint32_t e, bool monitored) noexcept SONORA_RT;
    // The track is, or was last callback and is still fading.
    bool takes(uint32_t e) const noexcept SONORA_RT { return active() && takes_[e] != 0; }

    // --- once a mix() call of `n` frames, `done` into a callback of `block` ---
    void begin_mix(uint64_t stamp, uint32_t n, uint32_t done, uint32_t block) noexcept SONORA_RT;
    // `share`: how much of the track's source is its input where this span
    // ends, 0 to 1.
    void weigh(uint32_t e, float share) noexcept SONORA_RT;
    // Adds w of `in`, the source after the fader and pan.
    void add(uint32_t e, const float* const in[2]) noexcept SONORA_RT;
    // Leaves 1 - w of the graph's own fader output. On a worker too: it only
    // reads what the audio thread set at an earlier level.
    void leave(uint32_t e, float* const out[2], uint32_t n) const noexcept SONORA_RT;
    // Adds the sum to the monitor outputs, under the Master fader's ramp.
    // Null for an output the device does not have.
    void sum_into(float* left, float* right, float gain_from, float gain_to) const noexcept SONORA_RT;

private:
    std::atomic<bool> on_{false};
    uint32_t tracks_ = 0;
    uint32_t max_block_ = 0;
    // The switch as a level, across the callback.
    float level_from_ = 0.0f;
    float level_to_ = 0.0f;
    uint64_t stamp_ = 0;
    uint32_t n_ = 0;
    uint32_t done_ = 0;
    uint32_t block_ = 1;
    std::unique_ptr<float[]> node_gain_;   // per plan node, to the Master; < 0: does not reach it
    std::unique_ptr<float[]> path_from_;   // per engine track
    std::unique_ptr<float[]> path_to_;
    std::unique_ptr<uint8_t[]> takes_;
    std::unique_ptr<float[]> from_;        // w at the span's start
    std::unique_ptr<float[]> to_;          // and its end, where the next starts
    std::unique_ptr<uint64_t[]> weighed_;  // the mix() call from_ is of
    std::unique_ptr<float[]> sum_;         // 2 x max_block
};

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The built-in high-pass and low-pass of a track strip (ADR-0371): minimum-
// phase Butterworth sections, 12 or 24 dB/oct, no latency. Neutral DSP
// (ADR-0008 §1); what the engine runs on the audio thread, after the
// track's source and before its inserts.
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::dsp {

// What the strip asks for. The engine carries it to the audio thread as
// one packed word, so a frequency never arrives without its switch.
struct TrackFilterParams {
    bool hp_on = false;
    bool hp_steep = false;   // 24 dB/oct; 12 otherwise
    float hp_hz = 80.0f;
    bool lp_on = false;
    bool lp_steep = false;
    float lp_hz = 12000.0f;
    bool operator==(const TrackFilterParams& o) const {
        return hp_on == o.hp_on && hp_steep == o.hp_steep && hp_hz == o.hp_hz &&
               lp_on == o.lp_on && lp_steep == o.lp_steep && lp_hz == o.lp_hz;
    }
    bool operator!=(const TrackFilterParams& o) const { return !(*this == o); }
};

// Frequencies to 0.01 Hz, 24 bits each, and the four switches above them.
std::uint64_t pack_track_filters(const TrackFilterParams& p) noexcept;
TrackFilterParams unpack_track_filters(std::uint64_t word) noexcept SONORA_RT;

class TrackFilterBank {
public:
    static constexpr int kMaxChannels = 2;
    // Coefficients move on a fixed grid of this many samples, counted from
    // the stage's engagement, so the output does not depend on how the
    // host cuts its blocks (live and offline render agree).
    static constexpr std::uint32_t kSubBlock = 32;
    static constexpr double kFadeSeconds = 0.010;
    static constexpr double kGlideSeconds = 0.020;

    explicit TrackFilterBank(double sample_rate = 48000.0) noexcept;
    // Not on the audio thread: forgets the state and snaps to the target.
    void set_sample_rate(double sample_rate) noexcept;

    void set_target(const TrackFilterParams& p) noexcept SONORA_RT;
    // Jumps to the target with clear state: a fresh render, or the strip's
    // engine track now plays another document track.
    void snap() noexcept SONORA_RT;
    // In place, `channels` planes of n samples. Leaves the planes untouched
    // (bit-exact) while both filters are out and faded.
    void process(float* const* planes, int channels, std::uint32_t n) noexcept SONORA_RT;
    // Some filter is in or still fading out.
    bool active() const noexcept;
    // Clears one channel's state in both filters: a side that starts
    // playing again does not ring with what it held when it stopped.
    void clear_channel(int c) noexcept SONORA_RT;
    // Every section's state is exactly 0: what a decay into silence ends
    // in (state below kStateFloor snaps to 0, so it never runs denormal).
    bool state_is_zero() const noexcept;
    static constexpr double kStateFloor = 1e-30;

private:
    struct Stage {
        bool high = false;
        bool want_on = false;
        bool want_steep = false;
        double want_hz = 1000.0;
        bool steep = false;
        double log_hz = 0.0;
        double mix = 0.0;        // 0 dry, 1 filtered
        std::uint32_t phase = 0; // samples since the last coefficient step
        int sections = 1;
        SvfState::Derived d[2];
        SvfState s[2][kMaxChannels];
    };

    bool idle(const Stage& st) const noexcept { return !st.want_on && st.mix == 0.0; }
    void reset_stage(Stage& st) noexcept SONORA_RT;
    void design(Stage& st) noexcept SONORA_RT;
    // At a grid point: the frequency's glide, a slope switched while dry.
    void step(Stage& st) noexcept SONORA_RT;
    void run(Stage& st, float* const* planes, int channels, std::uint32_t n) noexcept SONORA_RT;
    void run_span(Stage& st, float* const* planes, int channels, std::uint32_t at,
                  std::uint32_t len) noexcept SONORA_RT;

    double rate_ = 48000.0;
    double fade_step_ = 0.0;
    double glide_ = 0.0;
    Stage hp_;
    Stage lp_;
};

}  // namespace sonora::dsp

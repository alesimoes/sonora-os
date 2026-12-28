// SPDX-License-Identifier: GPL-3.0-or-later
//
// One pitch-shifted read of a delay line. The delay is base + x; x moves by
// (1 - ratio) samples a sample inside a window of kWindowMs, so the read runs
// faster or slower than the input. At the end of its sweep it jumps back by a
// lag chosen to match the waveform, and the old and new reads are crossfaded.
//
// - The delay knob is the average delay: the sweep is centred on the middle of
//   the window. It ends half a jump short of the centre, the jump foreseen
//   being the last one made, and so lands about half a jump past it. At a
//   ratio of exactly 1 nothing sweeps, so the read crossfades to the centre
//   and stays: the knob is then the delay itself.
//
// - Lag choice: the largest normalised cross-correlation between the signal
//   at the old read and at each candidate lag (S. Roucos, A. M. Wilgus, "High
//   quality time-scale modification for speech", ICASSP 1985). A lag of one or
//   more whole periods keeps the two reads in phase, where a fixed two-tap
//   crossfade would comb.
// - Crossfade: raised cosine, its level corrected by the measured correlation
//   (M. Fink, M. Holters, U. Zoelzer, "Signal-matched power-complementary
//   cross-fading and dry-wet mixing", DAFx-16), so matched material keeps its
//   level and so does unmatched.
// - Cost: one candidate lag a sample, so the search is the same small load
//   every sample and never a spike in one block.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/delay_line.h"
#include "sonora/rt.h"

namespace sonora::native::micro_pitch {

constexpr double kWindowMs = 20.0;
constexpr double kMinJumpMs = 5.0;   // the search spans 14 ms: one period down to 71 Hz
constexpr double kMaxJumpMs = 19.0;
constexpr double kCompareMs = 6.0;   // length of waveform compared per lag
constexpr double kFadeMs = 8.0;

class SpliceVoice {
public:
    void prepare(double sample_rate);  // allocates the fade table
    void reset() noexcept SONORA_RT;

    // The sample just pushed to `line` is delay 0. `base` is the shortest
    // delay in samples (>= 0); `ratio` the pitch ratio, above 1 upwards.
    float process(const dsp::DelayLine& line, double base, double ratio) noexcept SONORA_RT;

    // x, and the value it averages, in samples: what the tests hold to each
    // other.
    double offset() const noexcept { return x_; }
    double centre() const noexcept { return 0.5 * window_; }

private:
    void start_search(double base, bool up) noexcept SONORA_RT;
    void start_fade(double from, float rho) noexcept SONORA_RT;
    void park(const dsp::DelayLine& line, double base) noexcept SONORA_RT;
    void maybe_search(double base, double dx, double travel) noexcept SONORA_RT;
    float correlate(const dsp::DelayLine& line, std::int32_t ref, std::int32_t cand) const noexcept SONORA_RT;
    void search_step(const dsp::DelayLine& line) noexcept SONORA_RT;
    float score(const dsp::DelayLine& line, std::int32_t jump) const noexcept SONORA_RT;

    std::vector<float> fade_;  // the raised cosine, 0 to 1
    double window_ = 0.0, x_ = 0.0, x_old_ = 0.0;
    std::int32_t last_jump_ = 0, limit_ = 0;  // the jump made last; the longest one that fits
    std::int32_t stride_ = 1, compare_ = 0, min_jump_ = 0, coarse_ = 0, search_len_ = 0;
    // Search state.
    std::int32_t step_ = -1;  // -1: not searching
    std::int32_t ref_ = 0, best_jump_ = 0, centre_ = 0;
    float best_ = 0.0f;
    bool up_ = true;
    // Crossfade state.
    std::uint32_t fade_pos_ = 0;
    bool fading_ = false;
    float rho_ = 0.0f;
};

}  // namespace sonora::native::micro_pitch

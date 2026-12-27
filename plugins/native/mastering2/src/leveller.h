// SPDX-License-Identifier: GPL-3.0-or-later
//
// The low-end leveller (ADR-0389 section 7): eight bells from 40 to 250 Hz
// that move slowly until the bands lie on a line. The line is the song's own
// (least squares of the levels in dB against log frequency), or the profile's
// corridor, so it evens the low end without setting its amount or its slope.
#pragma once

#include <array>
#include <cstdint>

#include "low_end.h"
#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

// No boost under 40 Hz, all of it from 60 Hz: what a small speaker turns into
// heat and a large one into excursion.
constexpr double boost_floor(double hz) noexcept {
    return hz <= 40.0 ? 0.0 : (hz >= 60.0 ? 1.0 : (hz - 40.0) / 20.0);
}

class Leveller {
public:
    static constexpr std::uint32_t kBands = low_end::kBands;
    static constexpr double kRangeDb = 4.0;
    static constexpr double kQ = 3.0;
    // Samples between two looks at the levels.
    static constexpr std::uint32_t kUpdate = 256;

    void prepare(double sample_rate) noexcept;
    void reset() noexcept SONORA_RT;
    static double band_hz(std::uint32_t band) noexcept;

    // One undelayed mid sample. `paused`: a hit is playing, its energy is not
    // the sustained level this measures.
    void listen(double mid, bool paused) noexcept SONORA_RT;
    // Every kUpdate samples: `amount` 0..1.
    void update(double amount) noexcept SONORA_RT;
    void set_corridor(const float* db) noexcept SONORA_RT;

    // The bells for the next sample; then each channel through them.
    void advance() noexcept SONORA_RT;
    double apply(std::uint32_t channel, double x) noexcept SONORA_RT;

    // The correction asked for at band i, dB.
    double gain_db(std::uint32_t band) const noexcept { return wanted_[band]; }

private:
    using Bands = std::array<double, kBands>;
    void solve_interaction() noexcept;
    void deviation(const Bands& level, Bands& out) const noexcept SONORA_RT;

    double rate_ = 48000.0;
    dsp::BiquadCoeffs listen_c_[kBands];
    dsp::BiquadState listen_s_[kBands][2];
    Bands sum_{};             // energy since the last update
    std::uint32_t count_ = 0;  // samples in sum_
    Bands power_{};           // 3 s average, over weight_
    double weight_ = 0.0;     // the same average of 1: corrects the start
    double heard_ = 0.0;      // seconds listened to

    bool has_corridor_ = false;
    Bands corridor_{};

    double inverse_[kBands][kBands] = {};  // bell gains from wanted gains
    Bands wanted_{}, bell_{};
    dsp::SvfRamp ramp_[kBands];
    dsp::SvfState::Derived now_[kBands];
    dsp::SvfState state_[2][kBands];
};

}  // namespace sonora::native::mastering2

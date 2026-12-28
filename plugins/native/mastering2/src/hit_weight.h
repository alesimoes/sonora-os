// SPDX-License-Identifier: GPL-3.0-or-later
//
// Weight on kick and toms (ADR-0389 section 7): finds each hit in the low end
// and opens one bell on its fundamental for as long as it lasts. Between hits
// the signal passes a bell of 0 dB.
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

class HitWeight {
public:
    static constexpr std::uint32_t kControl = 32;  // samples per update()

    void prepare(double sample_rate) noexcept;
    void reset() noexcept SONORA_RT;

    // One undelayed mid sample.
    void listen(double mid) noexcept SONORA_RT;
    // Every kControl samples: the gain a hit gets, dB.
    void update(double gain_db) noexcept SONORA_RT;
    bool hit() const noexcept { return hit_; }
    double fundamental_hz() const noexcept { return hz_; }

    void advance() noexcept SONORA_RT;
    double apply(std::uint32_t channel, double x) noexcept SONORA_RT;

private:
    static constexpr std::uint32_t kTones = 4;     // bands the fundamental is read from
    static constexpr std::uint32_t kHistory = 96;  // updates, 12 ms at up to 192 kHz

    void detect() noexcept SONORA_RT;
    void read_fundamental(bool first) noexcept SONORA_RT;

    double rate_ = 48000.0, dt_ = 0.0;
    dsp::BiquadCoeffs low_c_[2], tone_c_[kTones];
    dsp::BiquadState low_s_[2], tone_s_[kTones];
    double fast_ = 0.0, slow_ = 0.0, tone_[kTones] = {};
    double fast_keep_ = 0.0, slow_keep_ = 0.0, tone_keep_ = 0.0;

    double history_[kHistory][kTones] = {};
    std::uint32_t history_pos_ = 0, history_back_ = 1;
    double before_tone_[kTones] = {};

    double heard_ = 0.0;  // seconds since the first signal
    bool hit_ = false;
    double age_ = 0.0;    // seconds since the hit began, or ended
    double before_ = 0.0, top_ = 0.0;
    double hz_ = 80.0;
    double open_ = 0.0;   // 0 closed, 1 open

    bool flat_ = true;
    dsp::SvfRamp bell_, shelf_;
    dsp::SvfState::Derived bell_now_, shelf_now_;
    dsp::SvfState state_[2][2];
};

}  // namespace sonora::native::mastering2

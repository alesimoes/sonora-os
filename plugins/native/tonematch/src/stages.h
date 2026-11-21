// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's two small stages around the network: the input gate and the
// 4-band trim EQ. Audio thread: fixed arithmetic, sized at prepare.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/tonematch.h"
#include "sonora/rt.h"

namespace sonora::native::tonematch {

// A noise gate before the network, as a guitarist puts one before a high
// gain amp: a peak follower (instant attack, 60 ms release) against the
// threshold, and the gain moved toward open in 2 ms and toward closed in
// 40 ms, so neither edge clicks. -96 dB (the control's floor) is "off":
// the gain is held at exactly 1 and the stage is bit-transparent.
class GateStage {
public:
    void prepare(double rate) noexcept {
        release_ = std::exp(-1.0 / (0.060 * rate));
        open_coef_ = 1.0 - std::exp(-1.0 / (0.002 * rate));
        close_coef_ = 1.0 - std::exp(-1.0 / (0.040 * rate));
        reset();
    }
    void reset() noexcept {
        env_ = 0.0;
        gain_ = 1.0;
    }
    // threshold_db per sample (the smoothed control).
    float tick(float x, double threshold_db) noexcept SONORA_RT {
        const double a = std::fabs(static_cast<double>(x));
        env_ = std::max(a, env_ * release_);
        if (threshold_db <= kOffDb && gain_ == 1.0) return x;
        const bool open = threshold_db <= kOffDb || env_ > dsp::db_to_gain(threshold_db);
        gain_ += ((open ? 1.0 : 0.0) - gain_) * (open ? open_coef_ : close_coef_);
        // Held exactly at the ends, so the open gate is transparent and the
        // closed one leaves no denormal tail.
        if (gain_ > 1.0 - 1e-9) gain_ = 1.0;
        if (gain_ < 1e-9) gain_ = 0.0;
        return static_cast<float>(x * gain_);
    }
    static constexpr double kOffDb = -95.999;

private:
    double env_ = 0.0, gain_ = 1.0;
    double release_ = 0.0, open_coef_ = 0.0, close_coef_ = 0.0;
};

// Four matched-design sections (biquad.h: M. Vicanek's matched second
// order filters, no cramping near Nyquist) run as trapezoidal SVFs, whose
// coefficients are ramped across each block so a moving gain never
// zippers. At 0 dB every section is exactly unity (m0 = 1, m1 = m2 = 0).
class TrimEq {
public:
    static constexpr int kBands = 4;

    void prepare(double rate) noexcept {
        rate_ = rate;
        for (int b = 0; b < kBands; ++b) {
            gain_db_[b] = 0.0;
            ramp_[b].set(coeffs(b, 0.0));
        }
        reset();
    }
    void reset() noexcept {
        for (auto& s : state_) s.reset();
    }
    // Moves band b to gain_db over the next `frames` samples.
    void target(int b, double gain_db, std::uint32_t frames) noexcept SONORA_RT {
        if (gain_db == gain_db_[b]) return;
        gain_db_[b] = gain_db;
        ramp_[b].ramp_to(coeffs(b, gain_db), frames);
    }
    // Band b at gain_db at once: prepare and reset, where the controls'
    // smoothers jump to their targets too.
    void jump(int b, double gain_db) noexcept SONORA_RT {
        gain_db_[b] = gain_db;
        ramp_[b].set(coeffs(b, gain_db));
    }
    float tick(float x) noexcept SONORA_RT {
        double y = x;
        for (int b = 0; b < kBands; ++b) y = state_[b].tick(ramp_[b].next(), y);
        return static_cast<float>(y);
    }

private:
    dsp::SvfCoeffs coeffs(int b, double gain_db) const noexcept SONORA_RT {
        static constexpr dsp::Shape kShape[kBands] = {dsp::Shape::LowShelf, dsp::Shape::Peak, dsp::Shape::Peak,
                                                      dsp::Shape::HighShelf};
        static constexpr double kHz[kBands] = {kEqLowHz, kEqLowMidHz, kEqHighMidHz, kEqHighHz};
        static constexpr double kQ[kBands] = {0.7071067811865476, kEqBellQ, kEqBellQ, 0.7071067811865476};
        const dsp::FilterSpec spec{kShape[b], kHz[b], kQ[b], gain_db};
        dsp::SvfCoeffs c = dsp::to_svf(dsp::design_matched(spec, rate_));
        // Flat: the same poles (so a ramp away from 0 dB moves only the
        // mix), with the mix set to exactly the input, so the flat EQ is
        // bit-transparent rather than unity within rounding.
        if (gain_db == 0.0) {
            c.m0 = 1.0;
            c.m1 = 0.0;
            c.m2 = 0.0;
        }
        return c;
    }

    double rate_ = 48000.0;
    double gain_db_[kBands] = {};
    dsp::SvfRamp ramp_[kBands];
    dsp::SvfState state_[kBands];
};

}  // namespace sonora::native::tonematch

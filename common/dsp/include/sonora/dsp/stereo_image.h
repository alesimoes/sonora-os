// SPDX-License-Identifier: GPL-3.0-or-later
//
// The stereo picture of a two-channel signal, for a meter's stereo screen:
// - correlation: Pearson correlation of L and R over an exponential window
//   of 1 s, in [-1, +1]; kNoCorrelation (2) while both sides are silent, 0
//   when only one side carries signal (nothing to correlate with);
// - balance_lr_db: right level minus left level in dB over 400 ms, positive
//   when right is louder, clamped to +-kBalanceClampDb, 0 when silent;
// - balance_ms_db: side level minus mid level in dB (M = (L+R)/2,
//   S = (L-R)/2) over 400 ms, clamped to +-kMsClampDb, kNoReading when
//   silent.
// "Silent" is a smoothed power below kSilencePower (-100 dBFS).
//
// Real-time: fixed state, no allocation; process() takes finite samples
// (the meter's sanitised copy) and keeps every running power out of the
// subnormal range on a target without FTZ.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::dsp {

class StereoImage {
public:
    static constexpr float kNoCorrelation = 2.0f;
    static constexpr float kNoReading = -200.0f;
    static constexpr float kBalanceClampDb = 40.0f;
    static constexpr float kMsClampDb = 120.0f;
    static constexpr double kSilencePower = 1e-10;
    static constexpr double kCorrelationSeconds = 1.0;
    static constexpr double kBalanceSeconds = 0.4;

    void prepare(double sample_rate) noexcept;
    void reset() noexcept;
    void process(const float* l, const float* r, std::uint32_t frames) noexcept SONORA_RT;

    float correlation() const noexcept;
    float balance_lr_db() const noexcept;
    float balance_ms_db() const noexcept;

private:
    double corr_keep_ = 0.0;   // per-sample one-pole coefficients
    double bal_keep_ = 0.0;
    double ll_ = 0.0, rr_ = 0.0, lr_ = 0.0;   // 1 s window
    double el_ = 0.0, er_ = 0.0;              // 400 ms window
    double em_ = 0.0, es_ = 0.0;
};

}  // namespace sonora::dsp

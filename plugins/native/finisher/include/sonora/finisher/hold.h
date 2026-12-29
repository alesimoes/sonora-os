// SPDX-License-Identifier: GPL-3.0-or-later
//
// Analyze, then hold (ADR-0356 section 20): the owner heard the correction
// move through a song, since every corrector here follows a 3 s memory. A
// Hold measures the mean band powers (Mid and Side) and the L/R powers over
// kAnalyseSeconds of signal, then answers with ONE static correction: a pure
// function of that measurement and the parameters in force, so a saved
// measurement gives the same filter from the first sample, whatever the
// transport does. Amount, Range, the limits and the target still act on it.
//
// The law is the running correctors' own at their steady state: private
// instances of them are prepared with an endless decision interval, which
// makes every smoother a step, and fed the mean once. The fast peak cuts
// are of the moment and not part of a static correction.
//
// Real time: prepare() allocates nothing but must run first; everything else
// is noexcept, allocation free and lock free.
#pragma once

#include <cstdint>

#include "sonora/finisher/stages.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/decider.h"

namespace sonora::finisher {

inline constexpr double kAnalyseSeconds = 10.0;

struct HoldMeasurement {
    BandArray mid{}, side{};  // mean band powers
    double left = 0.0, right = 0.0;  // mean squares
};

// The values a measurement is kept at, in thousandths of a dB: applied at the
// lock too, so that the live filter and the reopened one are the same numbers.
std::int32_t hold_millis(double power) noexcept SONORA_RT;
double hold_power(std::int32_t millis) noexcept SONORA_RT;

struct HoldCurves {
    BandArray mid{}, side{};  // dB, before the core's rounding and ceilings
    BandArray excess{};
    double air_db = 0.0;
    double gain_l = 1.0, gain_r = 1.0;
};

class Hold {
public:
    enum class Mode : std::uint8_t { Follow, Analysing, Held };

    // `table` must outlive this. interval: samples between two add_bands().
    void prepare(const tonaltrim::BandTable* table, const BandArray& centres, double rate,
                 std::uint32_t analysis_n, std::uint32_t interval) noexcept;
    Mode mode() const noexcept { return mode_; }
    // 0..1 of the signal asked for.
    double progress() const noexcept;
    // Moves whenever the measurement or the mode does.
    std::uint32_t generation() const noexcept { return generation_; }
    const HoldMeasurement& measurement() const noexcept { return held_; }

    void follow() noexcept SONORA_RT;
    void analyse() noexcept SONORA_RT;  // forgets what was held
    void set_measurement(const HoldMeasurement& m) noexcept SONORA_RT;
    // Analysing only; side may be null. A frame of signal, not of silence.
    void add_bands(const double* mid, const double* side) noexcept SONORA_RT;
    void add_balance(double l2, double r2) noexcept SONORA_RT;

    // Held only: the correction `p` asks of the measurement.
    void design(const Params& p, const BandArray& centres, bool mid_side) noexcept SONORA_RT;
    const HoldCurves& curves() const noexcept { return curves_; }
    // The static level compensation of the curves `mid` and `side` (dB): the
    // gain that keeps the measurement's K-weighted power, within +-6 dB.
    double level_gain(const BandArray& mid, const BandArray& side) const noexcept SONORA_RT;

private:
    Mode mode_ = Mode::Follow;
    std::uint32_t generation_ = 0;
    HoldMeasurement held_, sum_;
    std::uint64_t frames_ = 0, needed_ = 1, balance_frames_ = 0;
    BandArray k_weight_{};
    HoldCurves curves_;
    tonaltrim::Decider decider_;
    AirStage air_;
    WidthStage width_;
    BalanceStage balance_;
};

}  // namespace sonora::finisher

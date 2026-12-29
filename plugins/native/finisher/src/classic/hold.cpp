// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/hold.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/loudness.h"
#include "sonora/finisher/loudness_match.h"

namespace sonora::finisher {

namespace {

// An update interval no time constant is long against: every one-pole is 1.
constexpr std::uint32_t kEndless = 1u << 30;
constexpr double kPi = 3.14159265358979323846;

double response_power(const dsp::BiquadCoeffs& c, double w) noexcept {
    const std::complex<double> z = std::polar(1.0, -w), z2 = z * z;
    return std::norm((c.b0 + c.b1 * z + c.b2 * z2) / (1.0 + c.a1 * z + c.a2 * z2));
}

}  // namespace

std::int32_t hold_millis(double power) noexcept SONORA_RT {
    if (!(power > 1e-40)) return -400000;
    return static_cast<std::int32_t>(std::lround(std::clamp(10000.0 * std::log10(power), -400000.0, 400000.0)));
}

double hold_power(std::int32_t millis) noexcept SONORA_RT {
    return millis <= -400000 ? 0.0 : std::pow(10.0, std::min(millis, 400000) / 10000.0);
}

void Hold::prepare(const tonaltrim::BandTable* table, const BandArray& centres, double rate,
                   std::uint32_t analysis_n, std::uint32_t interval) noexcept {
    decider_.prepare(table, rate, kEndless, analysis_n, kMaxRangeDb);
    air_.prepare(centres, rate, kEndless);
    width_.prepare(centres, rate, kEndless);
    balance_.prepare(rate, kEndless);
    dsp::BiquadCoeffs k1, k2;
    dsp::k_weighting(rate, k1, k2);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double w = 2.0 * kPi * std::min(centres[b], 0.49 * rate) / rate;
        k_weight_[b] = response_power(k1, w) * response_power(k2, w);
    }
    needed_ = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::ceil(kAnalyseSeconds * rate / interval)));
}

double Hold::progress() const noexcept {
    if (mode_ != Mode::Analysing) return mode_ == Mode::Held ? 1.0 : 0.0;
    return std::min(1.0, static_cast<double>(frames_) / static_cast<double>(needed_));
}

void Hold::follow() noexcept SONORA_RT {
    if (mode_ == Mode::Follow) return;
    mode_ = Mode::Follow;
    ++generation_;
}

void Hold::analyse() noexcept SONORA_RT {
    mode_ = Mode::Analysing;
    sum_ = HoldMeasurement{};
    curves_ = HoldCurves{};
    frames_ = balance_frames_ = 0;
    ++generation_;
}

void Hold::set_measurement(const HoldMeasurement& m) noexcept SONORA_RT {
    held_ = m;
    mode_ = Mode::Held;
    ++generation_;
}

void Hold::add_balance(double l2, double r2) noexcept SONORA_RT {
    if (mode_ != Mode::Analysing || !(l2 + r2 >= tonaltrim::kSilencePower) || !(l2 + r2 < 1e12)) return;
    sum_.left += l2;
    sum_.right += r2;
    ++balance_frames_;
}

void Hold::add_bands(const double* mid, const double* side) noexcept SONORA_RT {
    if (mode_ != Mode::Analysing) return;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        sum_.mid[b] += mid[b];
        if (side != nullptr) sum_.side[b] += side[b];
    }
    if (++frames_ < needed_) return;
    const double n = static_cast<double>(frames_);
    const double nb = static_cast<double>(std::max<std::uint64_t>(1, balance_frames_));
    HoldMeasurement m;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        m.mid[b] = hold_power(hold_millis(sum_.mid[b] / n));
        m.side[b] = hold_power(hold_millis(sum_.side[b] / n));
    }
    m.left = hold_power(hold_millis(sum_.left / nb));
    m.right = hold_power(hold_millis(sum_.right / nb));
    set_measurement(m);
}

void Hold::design(const Params& p, const BandArray& centres, bool mid_side) noexcept SONORA_RT {
    tonaltrim::Params t;
    t.depth = p.depth;
    t.range_db = p.range_db;
    t.speed = p.speed;
    t.tonal_weight = p.profile.tonal_weight;
    t.low_hz = std::max(p.low_hz, p.profile.low_hz);
    t.high_hz = std::max(t.low_hz, std::min(p.high_hz, p.profile.high_hz));
    t.target_db = p.profile.target_db;
    decider_.reset();
    decider_.set_params(t);
    BandArray linked = held_.mid;
    if (mid_side)
        for (std::uint32_t b = 0; b < kBands; ++b) linked[b] += held_.side[b];
    decider_.update(linked.data());
    width_.reset();
    if (mid_side) width_.update(held_.mid.data(), held_.side.data(), p, false);
    air_.reset();
    air_.update(decider_.excess(), decider_.gains(), p, false);
    balance_.reset();
    if (mid_side) balance_.update(held_.left, held_.right, p.balance);
    curves_.excess = decider_.excess();
    curves_.air_db = air_.air_db();
    curves_.gain_l = balance_.gain_l();
    curves_.gain_r = balance_.gain_r();
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const bool in = centres[b] >= t.low_hz && centres[b] <= t.high_hz;
        curves_.mid[b] = decider_.gains()[b] + (in ? air_.air_db() * air_.weight(b) : 0.0);
        curves_.side[b] = width_.offsets()[b];
    }
}

double Hold::level_gain(const BandArray& mid, const BandArray& side) const noexcept SONORA_RT {
    double in = 0.0, out = 0.0;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        in += (held_.mid[b] + held_.side[b]) * k_weight_[b];
        out += (held_.mid[b] * std::pow(10.0, mid[b] / 10.0) + held_.side[b] * std::pow(10.0, side[b] / 10.0)) *
               k_weight_[b];
    }
    if (!(in > 0.0) || !(out > 0.0)) return 1.0;
    const double db = std::clamp(10.0 * std::log10(in / out), -LoudnessMatch::kMaxDb, LoudnessMatch::kMaxDb);
    return std::pow(10.0, db / 20.0);
}

}  // namespace sonora::finisher

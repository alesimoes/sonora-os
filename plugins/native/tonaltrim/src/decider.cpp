// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/decider.h"

#include <algorithm>
#include <cmath>

namespace sonora::tonaltrim {

namespace {

constexpr double kDbPerNeper = 4.3429448190325182;  // 10 / ln 10

double one_pole(double tau_s, double rate, std::uint32_t hop) noexcept SONORA_RT {
    return 1.0 - std::exp(-static_cast<double>(hop) / (tau_s * rate));
}

double db(double ratio) noexcept SONORA_RT { return 10.0 * std::log10(std::max(ratio, 1e-30)); }

// Mean of v over the bands flagged on; 0 when none.
double mean_on(const std::array<double, kBands>& v, const std::array<bool, kBands>& on) noexcept SONORA_RT {
    double s = 0.0;
    int n = 0;
    for (std::uint32_t b = 0; b < kBands; ++b)
        if (on[b]) {
            s += v[b];
            ++n;
        }
    return n > 0 ? s / n : 0.0;
}

}  // namespace

void Decider::prepare(const BandTable* table, double rate, std::uint32_t hop,
                      std::uint32_t analysis_n, double range_cap_db) noexcept {
    table_ = table;
    rate_ = rate;
    hop_ = hop;
    cap_db_ = range_cap_db;
    slow_alpha_ = one_pole(kSlowTauSeconds, rate, hop);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        // The peak detector averages over twice the band's attack time: a
        // 30 ms burst still reads within 1-2 dB of its level, and the
        // estimate has enough dof to be told from noise.
        const double tau = 2.0 * attack_seconds(table->centre_hz[b]);
        fast_alpha_[b] = one_pole(tau, rate, hop);
        // Independent Hann frames are about n/2 apart; an exponential
        // average over tau holds 2 tau / spacing of them.
        const double frames = std::max(1.0, 2.0 * tau * rate / (analysis_n / 2.0));
        // The excess subtracts a two-neighbour trend: x 1.22 (sqrt 1.5).
        peak_sigma_db_[b] = kDbPerNeper * std::sqrt(1.5 / (table->bins_eff[b] * frames));
    }
    set_params(sanitize(Params{}));
    reset();
}

void Decider::reset() noexcept {
    primed_ = false;
    slow_.fill(0.0);
    fast_.fill(0.0);
    slow_shape_.fill(0.0);
    fast_shape_.fill(0.0);
    active_.fill(false);
    target_.fill(0.0);
    gain_.fill(0.0);
    excess_.fill(0.0);
    peak_excess_.fill(0.0);
}

void Decider::set_params(const Params& p) noexcept SONORA_RT {
    params_ = p;
    range_db_ = std::min(p.range_db, cap_db_);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double fc = table_->centre_hz[b];
        const double floor_s = 2.0 / fc;  // never faster than two periods
        const double atk = std::max(attack_seconds(fc) / p.speed, floor_s);
        const double rel = std::max(4.0 * attack_seconds(fc) / p.speed, floor_s);
        attack_alpha_[b] = one_pole(atk, rate_, hop_);
        release_alpha_[b] = one_pole(rel, rate_, hop_);
        in_range_[b] = fc >= p.low_hz && fc <= p.high_hz;
    }
}

void Decider::band_shapes(const double* power, std::array<bool, kBands>& on) noexcept SONORA_RT {
    std::array<double, kBands> slow_db{}, fast_db{};
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double r = power[b] / table_->pink_ref[b];
        if (!primed_) {
            slow_[b] = r;
            fast_[b] = r;
        } else {
            slow_[b] += slow_alpha_ * (r - slow_[b]);
            fast_[b] += fast_alpha_[b] * (r - fast_[b]);
        }
        slow_db[b] = db(slow_[b]);
        fast_db[b] = db(fast_[b]);
        on[b] = in_range_[b] && power[b] > kBandFloorPower;
    }
    primed_ = true;
    // Shape, not level: each curve minus its own mean over the active bands
    // (ADR-0333 §3), so a louder passage moves nothing.
    const double ms = mean_on(slow_db, on), mf = mean_on(fast_db, on);
    const double mt = mean_on(params_.target_db, on);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        slow_shape_[b] = slow_db[b] - ms;
        fast_shape_[b] = fast_db[b] - mf;
        target_shape_[b] = params_.target_db[b] - mt;
    }
}

double Decider::peak_cut(std::uint32_t b, const std::array<bool, kBands>& on) noexcept SONORA_RT {
    double trend = 0.0;
    int n = 0;
    if (b > 0 && on[b - 1]) {
        trend += fast_shape_[b - 1];
        ++n;
    }
    if (b + 1 < kBands && on[b + 1]) {
        trend += fast_shape_[b + 1];
        ++n;
    }
    if (n == 0) return 0.0;
    trend /= n;
    // Over the local trend (a resonance sticks out of its neighbours) AND
    // over its own slow average (a steady colour is the tonal corrector's).
    const double excess = std::min(fast_shape_[b] - trend, fast_shape_[b] - slow_shape_[b]);
    peak_excess_[b] = excess;
    if (excess <= kPeakThresholdDb + kPeakSigmas * peak_sigma_db_[b]) return 0.0;
    return -(excess - kPeakThresholdDb);
}

void Decider::update(const double* power) noexcept SONORA_RT {
    double total = 0.0;
    for (std::uint32_t b = 0; b < kBands; ++b) total += power[b];
    std::array<double, kBands> t{};
    if (!(total >= kSilencePower)) {
        // Silence (or a non-finite frame): hold the averages, let go.
        active_.fill(false);
        smooth_towards(t);
        return;
    }
    std::array<bool, kBands> on{};
    band_shapes(power, on);
    int active_bands = 0;
    for (bool o : on) active_bands += o ? 1 : 0;
    const double w = params_.tonal_weight;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        excess_[b] = slow_shape_[b] - target_shape_[b];
        if (!on[b] || active_bands < 3) {
            active_[b] = false;
            continue;
        }
        const double slow = target_shape_[b] - slow_shape_[b];
        const double c = w * slow + (1.0 - w) * peak_cut(b, on);
        const double mag = std::fabs(c);
        if (!active_[b] && mag >= kDeadZoneDb) active_[b] = true;
        if (active_[b] && mag < kReleaseZoneDb) active_[b] = false;
        // The one hard clamp, after the sum (plan §5).
        t[b] = active_[b] ? std::clamp(params_.depth * c, -range_db_, range_db_) : 0.0;
    }
    smooth_towards(t);
}

void Decider::smooth_towards(const std::array<double, kBands>& t) noexcept SONORA_RT {
    target_ = t;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        // Attack when the gain goes down (a cut arriving), release when up.
        const double a = t[b] < gain_[b] ? attack_alpha_[b] : release_alpha_[b];
        double g = gain_[b] + a * (t[b] - gain_[b]);
        // Snap to the target under 1e-6 dB: the decay ends in an exact 0
        // (an exact identity filter, no denormal tail).
        if (std::fabs(g - t[b]) < 1e-6) g = t[b];
        gain_[b] = std::clamp(g, -range_db_, range_db_);
    }
}

}  // namespace sonora::tonaltrim

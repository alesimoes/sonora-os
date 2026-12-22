// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/stages.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher {

namespace {

constexpr double kSlowTauSeconds = 3.0;    // the same memory as the tonal corrector
constexpr double kSmoothTauSeconds = 0.5;  // how fast a width move lands
constexpr double kAirTauSeconds = 1.0;
constexpr double kBandFloorPower = 1e-11;
constexpr double kSnapDb = 1e-6;
// The shelf starts under kAirFromHz so that the first air band is not a step.
constexpr double kAirKneeHz = 3000.0;
// +120 dB re full scale: a fault upstream, not programme. The SDK base
// silences such input before the core sees it; a core used directly holds
// its averages instead of learning from it.
constexpr double kAbsurdPower = 1e12;
// +30 dB re full scale: over it the envelope is a fault's tail, and the
// programme level must not learn it (it would take minutes to forget).
constexpr double kProgrammeMaxPower = 1e3;

double db10(double ratio) noexcept SONORA_RT { return 10.0 * std::log10(std::max(ratio, 1e-30)); }

// Towards t by alpha, ending exactly on it (no denormal tail, an exact 0).
double glide(double v, double t, double alpha) noexcept SONORA_RT {
    const double n = v + alpha * (t - v);
    return std::fabs(n - t) < kSnapDb ? t : n;
}

double dead_zone(double d, double zone) noexcept SONORA_RT {
    const double m = std::fabs(d) - zone;
    return m <= 0.0 ? 0.0 : (d > 0.0 ? m : -m);
}

bool in_limits(double hz, const Params& p) noexcept SONORA_RT {
    return hz >= std::max(p.low_hz, p.profile.low_hz) && hz <= std::min(p.high_hz, p.profile.high_hz);
}

}  // namespace

double one_pole(double tau_s, double rate, double interval_samples) noexcept SONORA_RT {
    return 1.0 - std::exp(-interval_samples / (tau_s * rate));
}

// --- width ----------------------------------------------------------------

void WidthStage::prepare(const BandArray& centre_hz, double rate, std::uint32_t interval) noexcept {
    centre_hz_ = centre_hz;
    slow_alpha_ = one_pole(kSlowTauSeconds, rate, interval);
    smooth_alpha_ = one_pole(kSmoothTauSeconds, rate, interval);
    reset();
}

void WidthStage::reset() noexcept SONORA_RT {
    pm_.fill(0.0);
    ps_.fill(0.0);
    offset_.fill(0.0);
    width_db_ = 0.0;
    primed_ = false;
}

void WidthStage::update(const double* pm, const double* ps, const Params& p, bool silent) noexcept SONORA_RT {
    // Silence holds everything: a pause between two phrases must not let
    // the image collapse and re-open (the decider's fast gains do let go;
    // these move over half a second and would be heard coming back).
    if (silent) return;
    double sum_m = 0.0, sum_s = 0.0;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        pm_[b] = primed_ ? pm_[b] + slow_alpha_ * (pm[b] - pm_[b]) : pm[b];
        ps_[b] = primed_ ? ps_[b] + slow_alpha_ * (ps[b] - ps_[b]) : ps[b];
        sum_m += pm_[b];
        sum_s += ps_[b];
        double want = 0.0;
        if (in_limits(centre_hz_[b], p) && pm_[b] > kBandFloorPower) {
            const double ratio_db = db10(ps_[b] / pm_[b]);
            if (ratio_db > kMonoBandDb) {
                want = p.width * 0.5 * dead_zone(p.profile.side_db[b] - ratio_db, kWidthDeadZoneDb);
                if (centre_hz_[b] >= kAmbienceFromHz) want += p.ambience * kMaxAmbienceDb;
                want = std::clamp(want, -kMaxSideDb, kMaxSideDb);
                if (centre_hz_[b] < kMonoSafeHz) want = std::min(want, 0.0);
            }
        }
        offset_[b] = glide(offset_[b], want, smooth_alpha_);
    }
    primed_ = true;
    width_db_ = sum_m > kBandFloorPower ? std::clamp(db10(sum_s / sum_m), -60.0, 12.0) : 0.0;
}

// --- air ------------------------------------------------------------------

void AirStage::prepare(const BandArray& centre_hz, double rate, std::uint32_t interval) noexcept {
    centre_hz_ = centre_hz;
    alpha_ = one_pole(kAirTauSeconds, rate, interval);
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double t = std::log(centre_hz[b] / kAirKneeHz) / std::log(kAirFullHz / kAirKneeHz);
        weight_[b] = std::clamp(t, 0.0, 1.0);
    }
    reset();
}

void AirStage::reset() noexcept SONORA_RT {
    air_ = 0.0;
    open_db_ = 0.0;
}

void AirStage::update(const BandArray& excess, const BandArray& gains, const Params& p, bool silent) noexcept SONORA_RT {
    if (silent) return;  // held, as the width is
    double e_mid = 0.0, g_mid = 0.0, e_high = 0.0, g_high = 0.0;
    int n_mid = 0, n_high = 0;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double hz = centre_hz_[b];
        if (!in_limits(hz, p)) continue;
        // An empty band reads as -300 dB of "excess": bounded, so one dead
        // band does not decide the whole range.
        const double e = std::clamp(excess[b], -24.0, 24.0);
        if (hz >= kMidLoHz && hz <= kMidHiHz) {
            e_mid += e;
            g_mid += gains[b];
            ++n_mid;
        } else if (hz >= kAirFromHz) {
            e_high += e;
            g_high += gains[b];
            ++n_high;
        }
    }
    double want = 0.0;
    if (n_mid >= 2 && n_high >= 2) {
        open_db_ = e_high / n_high - e_mid / n_mid;
        // What the spectral corrector already lifts is not asked for twice.
        const double left = -(open_db_ + g_high / n_high - g_mid / n_mid);
        want = std::clamp(p.open * (left - kAirDeadZoneDb), 0.0, std::min(p.profile.air_max_db, kMaxAirDb));
    } else {
        open_db_ = 0.0;
    }
    air_ = glide(air_, want, alpha_);
}

// --- balance --------------------------------------------------------------

void BalanceStage::prepare(double rate, std::uint32_t hop) noexcept {
    slow_alpha_ = one_pole(kSlowTauSeconds, rate, hop);
    smooth_alpha_ = one_pole(2.0 * kSmoothTauSeconds, rate, hop);
    reset();
}

void BalanceStage::reset() noexcept SONORA_RT {
    pl_ = pr_ = 0.0;
    imbalance_db_ = corr_db_ = 0.0;
    gain_l_ = gain_r_ = 1.0;
    primed_ = false;
}

void BalanceStage::update(double mean_l2, double mean_r2, double amount) noexcept SONORA_RT {
    // Silence keeps what was learnt: a pause must not re-centre the mix.
    const double sum = mean_l2 + mean_r2;
    if (sum >= tonaltrim::kSilencePower && sum < kAbsurdPower) {
        pl_ = primed_ ? pl_ + slow_alpha_ * (mean_l2 - pl_) : mean_l2;
        pr_ = primed_ ? pr_ + slow_alpha_ * (mean_r2 - pr_) : mean_r2;
        primed_ = true;
        imbalance_db_ = std::clamp(db10(std::max(pl_, 1e-12) / std::max(pr_, 1e-12)), -24.0, 24.0);
    }
    const double want =
        std::clamp(amount * dead_zone(imbalance_db_, kBalanceDeadZoneDb), -kMaxBalanceDb, kMaxBalanceDb);
    corr_db_ = glide(corr_db_, want, smooth_alpha_);
    if (corr_db_ == 0.0) {
        gain_l_ = gain_r_ = 1.0;  // exact identity when there is nothing to do
        return;
    }
    gain_l_ = std::pow(10.0, -0.5 * corr_db_ / 20.0);
    gain_r_ = std::pow(10.0, 0.5 * corr_db_ / 20.0);
}

// --- dynamics -------------------------------------------------------------

bool Dynamics::prepare(double rate, std::uint32_t channels) noexcept {
    if (channels == 0 || channels > kMaxChannels) return false;
    rate_ = rate;
    channels_ = channels;
    // Matched design (Vicanek 2016): no cramping, though at 80 Hz either would do.
    hpf_ = dsp::design_matched({dsp::Shape::HighPass, kSidechainHz, 0.7071067811865476, 0.0}, rate);
    env_alpha_ = one_pole(0.010, rate, 1.0);  // a 10 ms RMS window
    prog_alpha_ = one_pole(kSlowTauSeconds, rate, kGrid);
    set(DynamicsSpec{}, 0.0);
    reset();
    return true;
}

void Dynamics::reset() noexcept SONORA_RT {
    env_ = prog_ = 0.0;
    for (auto& s : hpf_state_) s.reset();
    g_db_ = 0.0;
    lin_ = lin_goal_ = 1.0;
    lin_step_ = 0.0;
    peak_gr_ = 0.0;
    tick_ = 0;
    warm_ = 0;
}

void Dynamics::set(const DynamicsSpec& spec, double amount) noexcept SONORA_RT {
    threshold_db_ = spec.threshold_db;
    const double ratio = 1.0 + amount * (spec.ratio - 1.0);
    slope_ = 1.0 - 1.0 / std::max(ratio, 1.0);
    max_gr_db_ = std::min(spec.max_gr_db, kMaxGainReductionDb);
    attack_alpha_ = one_pole(spec.attack_ms * 0.001, rate_, kGrid);
    release_alpha_ = one_pole(spec.release_ms * 0.001, rate_, kGrid);
}

void Dynamics::decide() noexcept SONORA_RT {
    lin_ = lin_goal_;  // the ramp ends exactly where it aimed
    double reduce = 0.0;
    if (env_ > freeze_power_ && env_ < kProgrammeMaxPower) {
        // The first 3 s are a plain running mean, so a fade-in is not read
        // as a burst over an empty history.
        const double a = std::max(prog_alpha_, 1.0 / (static_cast<double>(warm_) + 1.0));
        prog_ += a * (env_ - prog_);
        if (warm_ < 0xFFFFFFFFu) ++warm_;
        const double over = db10(env_ / std::max(prog_, 1e-12)) - threshold_db_;
        // Soft knee (quadratic between -knee/2 and +knee/2), then the slope.
        const double k = over + 0.5 * kKneeDb;
        if (over >= 0.5 * kKneeDb) reduce = slope_ * over;
        else if (k > 0.0) reduce = slope_ * k * k / (2.0 * kKneeDb);
        reduce = std::min(reduce, max_gr_db_);
    }
    const double target = -reduce;
    g_db_ = glide(g_db_, target, target < g_db_ ? attack_alpha_ : release_alpha_);
    peak_gr_ = std::max(peak_gr_, -g_db_);
    lin_goal_ = g_db_ == 0.0 ? 1.0 : std::pow(10.0, g_db_ / 20.0);
    lin_step_ = (lin_goal_ - lin_) / kGrid;
}

void Dynamics::process(double* const* ch, std::uint32_t n) noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < n; ++i) {
        double ms = 0.0;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            double d = hpf_state_[c].tick(hpf_, ch[c][i]);
            if (!std::isfinite(d)) {
                // One NaN or inf in would live on in the recursive state
                // and blind the detector until the next reset.
                hpf_state_[c].reset();
                d = 0.0;
            }
            ms += d * d;
        }
        ms /= channels_;
        if (!(ms < kAbsurdPower)) ms = kAbsurdPower;  // also catches NaN
        env_ += env_alpha_ * (ms - env_);
        if ((tick_++ & (kGrid - 1)) == 0) decide();
        lin_ += lin_step_;
        if (lin_ != 1.0)
            for (std::uint32_t c = 0; c < channels_; ++c) ch[c][i] *= lin_;
    }
}

}  // namespace sonora::finisher

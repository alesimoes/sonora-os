// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/core.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/denormals.h"
#include "sonora/tonaltrim/bands.h"

namespace sonora::finisher {

namespace {

// The curves handed to the FIR are rounded to 1/32 dB (exact in binary).
// The slow averages never stop drifting by micro-dB on real programme, and
// an unrounded curve would be redesigned every cycle for a change nobody
// can hear; a rounded one is redesigned only when a band moves a step.
constexpr double kGainStepDb = 1.0 / 32.0;

double quantise(double db) noexcept SONORA_RT { return std::round(db / kGainStepDb) * kGainStepDb; }

// Which hop of the cycle carries which task (config.h, Plan::period).
struct Schedule {
    std::uint32_t analyse0, analyse1, design0, design1;
};

Schedule schedule_for(std::uint32_t period) noexcept SONORA_RT {
    if (period >= 4) return {0, 1, 2, 3};
    if (period == 2) return {0, 0, 1, 1};
    return {0, 0, 0, 0};
}

}  // namespace

bool FinisherCore::prepare(double rate, std::uint32_t channels, Quality quality, Variant variant) {
    if (!make_plan(rate, channels, quality, variant, plan_)) return false;
    const tonaltrim::Geometry& g = plan_.geo;
    if (!analyzer_.prepare(rate, g.analysis_n)) return false;
    if (!fir_.prepare(rate, g.fir_taps, g.conv_n, g.hop) || !fir_.limit_low_boost(kNoBoostHz)) return false;
    centres_ = tonaltrim::band_centres();
    const std::uint32_t interval = g.hop * plan_.period;
    decider_.prepare(&analyzer_.bands(), rate, interval, g.analysis_n, kMaxRangeDb);
    width_.prepare(centres_, rate, interval);
    air_.prepare(centres_, rate, interval);
    balance_.prepare(rate, g.hop);
    if (!dynamics_.prepare(rate, channels)) return false;
    hold_.prepare(&analyzer_.bands(), centres_, rate, g.analysis_n, interval);
    sched_.prepare(channels, g.hop);
    hist_.assign(static_cast<std::size_t>(channels) * g.history, 0.0);
    scratch_.assign(static_cast<std::size_t>(channels) * g.hop, 0.0);
    mono_.assign(g.analysis_n, 0.0);
    params_ = sanitize(params_);
    pending_ = params_;
    has_pending_ = true;
    reset();
    return true;
}

void FinisherCore::reset() noexcept SONORA_RT {
    sched_.reset();
    fir_.reset();
    decider_.reset();
    width_.reset();
    air_.reset();
    balance_.reset();
    dynamics_.reset();
    std::fill(hist_.begin(), hist_.end(), 0.0);
    for (BandArray& p : power_) p.fill(0.0);
    mid_.fill(0.0);
    side_.fill(0.0);
    prev_gain_l_ = prev_gain_r_ = 1.0;
    hops_ = 0;
    silent_run_ = plan_.geo.history;
    land();
}

void FinisherCore::set_params(const Params& p) noexcept SONORA_RT {
    pending_ = sanitize(p);
    has_pending_ = true;
}

void FinisherCore::process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT {
    const dsp::DenormalGuard guard;
    sched_.process(in, out, frames, [this]() noexcept { run_hop(); });
}

void FinisherCore::take_params() noexcept SONORA_RT {
    if (!has_pending_) return;
    has_pending_ = false;
    params_ = pending_;
    tonaltrim::Params t;
    t.depth = params_.depth;
    // Straight to the decider: tonaltrim::sanitize() would clamp the range
    // to Tonal Trim's own 3 dB. The decider's cap (kMaxRangeDb, prepare())
    // is the ceiling here, and params_ is already sanitized.
    t.range_db = params_.range_db;
    t.speed = params_.speed;
    t.tonal_weight = params_.profile.tonal_weight;
    t.low_hz = std::max(params_.low_hz, params_.profile.low_hz);
    t.high_hz = std::max(t.low_hz, std::min(params_.high_hz, params_.profile.high_hz));
    t.target_db = params_.profile.target_db;
    decider_.set_params(t);
    dynamics_.set(params_.profile.dynamics, params_.dynamics);
}

void FinisherCore::measure_balance() noexcept SONORA_RT {
    const std::uint32_t hop = plan_.geo.hop;
    const double* l = sched_.hop_in(0);
    const double* r = sched_.hop_in(1);
    double sl = 0.0, sr = 0.0;
    for (std::uint32_t i = 0; i < hop; ++i) {
        sl += l[i] * l[i];
        sr += r[i] * r[i];
    }
    hold_.add_balance(sl / hop, sr / hop);
    if (hold_.mode() == Hold::Mode::Follow) balance_.update(sl / hop, sr / hop, params_.balance);
}

void FinisherCore::push_history() noexcept SONORA_RT {
    const tonaltrim::Geometry& g = plan_.geo;
    const std::uint32_t keep = g.history - g.hop;
    for (std::uint32_t c = 0; c < plan_.channels; ++c) {
        double* h = history(c);
        std::copy(h + g.hop, h + g.history, h);
        std::copy(sched_.hop_in(c), sched_.hop_in(c) + g.hop, h + keep);
    }
    if (!plan_.mid_side) return;
    double* m = history(0) + keep;
    double* s = history(1) + keep;
    for (std::uint32_t i = 0; i < g.hop; ++i) {
        const double l = m[i], r = s[i];
        m[i] = 0.5 * (l + r);
        s[i] = 0.5 * (l - r);
    }
}

void FinisherCore::analyse(std::uint32_t which) noexcept SONORA_RT {
    const tonaltrim::Geometry& g = plan_.geo;
    const std::uint32_t at = g.history - g.analysis_n;
    if (plan_.mid_side || plan_.channels == 1) {
        analyzer_.band_powers(history(which) + at, power_[which].data());
        return;
    }
    // Track, stereo: one frame of the channels' sum. A source panned to one
    // side reads 6 dB low in level and the same in shape, which is all the
    // decider uses; only out-of-phase content is missed.
    const double* l = history(0) + at;
    const double* r = history(1) + at;
    for (std::uint32_t i = 0; i < g.analysis_n; ++i) mono_[i] = 0.5 * (l[i] + r[i]);
    analyzer_.band_powers(mono_.data(), power_[0].data());
}

void FinisherCore::decide() noexcept SONORA_RT {
    BandArray linked = power_[0];
    if (plan_.mid_side) {
        // mean(L^2, R^2) = M^2 + S^2: the pair's energy, as Tonal Trim's
        // linked mode measures it (ADR-0333 section 4).
        for (std::uint32_t b = 0; b < kBands; ++b) linked[b] += power_[1][b];
    }
    double total = 0.0;
    for (double p : linked) total += p;
    // A frame beyond +120 dB re full scale is a fault upstream (the SDK base
    // silences it first): skipped whole, so no average learns from it.
    if (!(total < 1e12)) return;
    if (total < quiet_floor_) {
        // Modern only (0 in Classic): a stem's bleed is held as silence, so
        // the phrase after it is not corrected for the bleed's shape.
        linked.fill(0.0);
        total = 0.0;
    }
    const bool silent = !(total >= tonaltrim::kSilencePower);
    if (!silent) hold_.add_bands(power_[0].data(), plan_.mid_side ? power_[1].data() : nullptr);
    if (hold_.mode() != Hold::Mode::Follow) {
        use_held();
        return;
    }
    decider_.update(linked.data());
    if (plan_.mid_side) width_.update(power_[0].data(), power_[1].data(), params_, silent);
    air_.update(decider_.excess(), decider_.gains(), params_, silent);

    const double lo = std::max(params_.low_hz, params_.profile.low_hz);
    const double hi = std::min(params_.high_hz, params_.profile.high_hz);
    const BandArray& g = decider_.gains();
    const BandArray& off = width_.offsets();
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const bool in = centres_[b] >= lo && centres_[b] <= hi;
        const double air = in ? air_.air_db() * air_.weight(b) : 0.0;
        const double top = std::min(kMaxTotalDb, low_boost_ceiling_db(centres_[b], params_.range_db));
        const double m = std::clamp(g[b] + air, -kMaxTotalDb, top);
        mid_[b] = quantise(m);
        side_[b] = quantise(std::min(m + (plan_.mid_side ? off[b] : 0.0), top));
    }
}

// The curves in force under Analyze: flat while it measures, then the held
// measurement's, through the same ceilings and rounding as the live ones.
void FinisherCore::use_held() noexcept SONORA_RT {
    mid_.fill(0.0);
    side_.fill(0.0);
    held_level_ = 1.0;
    if (hold_.mode() != Hold::Mode::Held) return;
    hold_.design(params_, centres_, plan_.mid_side);
    const HoldCurves& held = hold_.curves();
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double top = std::min(kMaxTotalDb, low_boost_ceiling_db(centres_[b], params_.range_db));
        const double m = std::clamp(held.mid[b], -kMaxTotalDb, top);
        mid_[b] = quantise(m);
        side_[b] = quantise(std::min(m + (plan_.mid_side ? held.side[b] : 0.0), top));
    }
    held_level_ = hold_.level_gain(mid_, side_);
}

void FinisherCore::land() noexcept SONORA_RT {
    take_params();
    if (hold_.mode() != Hold::Mode::Held) return;
    use_held();
    fir_.set_gains(0, mid_);
    if (plan_.curves == 2) fir_.set_gains(1, side_);
    fir_.commit();
    prev_gain_l_ = hold_.curves().gain_l;
    prev_gain_r_ = hold_.curves().gain_r;
}

void FinisherCore::apply_filters() noexcept SONORA_RT {
    const tonaltrim::Geometry& g = plan_.geo;
    const std::uint32_t seg_at = g.history - g.lookahead - g.conv_n;
    for (std::uint32_t c = 0; c < plan_.channels; ++c)
        fir_.apply(plan_.mid_side ? c : 0, history(c) + seg_at, scratch_.data() + c * g.hop);
    fir_.commit();
    if (!plan_.mid_side) return;
    double* m = scratch_.data();
    double* s = scratch_.data() + g.hop;
    for (std::uint32_t i = 0; i < g.hop; ++i) {
        const double mi = m[i], si = s[i];
        m[i] = mi + si;
        s[i] = mi - si;
    }
}

void FinisherCore::finish_hop() noexcept SONORA_RT {
    const std::uint32_t hop = plan_.geo.hop;
    double* rows[2] = {scratch_.data(), scratch_.data() + (plan_.channels > 1 ? hop : 0)};
    if (plan_.mid_side) {
        const bool follow = hold_.mode() == Hold::Mode::Follow;
        const double gl = follow ? balance_.gain_l() : hold_.curves().gain_l;
        const double gr = follow ? balance_.gain_r() : hold_.curves().gain_r;
        if (gl != 1.0 || gr != 1.0 || prev_gain_l_ != 1.0 || prev_gain_r_ != 1.0) {
            // A straight line from the last hop's gains to this hop's.
            const double dl = (gl - prev_gain_l_) / hop, dr = (gr - prev_gain_r_) / hop;
            for (std::uint32_t i = 0; i < hop; ++i) {
                rows[0][i] *= prev_gain_l_ + dl * (i + 1);
                rows[1][i] *= prev_gain_r_ + dr * (i + 1);
            }
        }
        prev_gain_l_ = gl;
        prev_gain_r_ = gr;
    }
    dynamics_.process(rows, hop);
    for (std::uint32_t c = 0; c < plan_.channels; ++c) std::copy(rows[c], rows[c] + hop, sched_.hop_out(c));
}

// The work grid (which hop analyses, decides, designs) is counted from the
// first sound after an idle history, not from reset: otherwise a host that
// ran one more silent block before the programme (a preroll, a warm-up, a
// state restored a block later) put the analyses on other hops and heard a
// slightly different sound (bundle driver, state scenario: Track's 4-hop
// cycle against a 2-hop block). From reset the grid is where it always
// was; through a pause the decisions keep their cadence, so the release
// times are unchanged, and only the onset after it re-aligns the cycle.
void FinisherCore::align_grid() noexcept SONORA_RT {
    const std::uint32_t hop = plan_.geo.hop;
    bool zero = true;
    for (std::uint32_t c = 0; c < plan_.channels && zero; ++c) {
        const double* x = sched_.hop_in(c);
        for (std::uint32_t i = 0; i < hop; ++i) {
            if (x[i] != 0.0) {
                zero = false;
                break;
            }
        }
    }
    const std::uint32_t full = plan_.geo.history;
    if (!zero && silent_run_ >= full) hops_ = 0;
    silent_run_ = zero ? std::min(full, silent_run_ + hop) : 0;
}

void FinisherCore::run_hop() noexcept SONORA_RT {
    take_params();
    align_grid();
    if (plan_.mid_side) measure_balance();
    push_history();
    const Schedule s = schedule_for(plan_.period);
    const auto phase = static_cast<std::uint32_t>(hops_ % plan_.period);
    const bool two = plan_.analyses == 2;
    if (phase == s.analyse0) analyse(0);
    if (two && phase == s.analyse1) analyse(1);
    if (phase == (two ? s.analyse1 : s.analyse0)) decide();
    if (phase == s.design0) fir_.set_gains(0, mid_);
    if (plan_.curves == 2 && phase == s.design1) fir_.set_gains(1, side_);
    apply_filters();
    finish_hop();
    ++hops_;
}

}  // namespace sonora::finisher

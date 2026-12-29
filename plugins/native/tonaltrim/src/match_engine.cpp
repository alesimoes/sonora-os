// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/match_engine.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/denormals.h"
#include "sonora/dsp/loudness.h"
#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

namespace {

constexpr double kPi = 3.14159265358979323846;
// Under this a bin's power is a floor, not a measurement (-200 dB).
constexpr double kPowerFloor = 1e-20;
// The K-weighting is the standard's own 48 kHz filter pair at every rate, read
// under its Nyquist; what is summed for the loudness lies in 20 Hz .. 20 kHz.
constexpr double kLevelRate = 48000.0, kLevelMaxHz = 22000.0;
constexpr double kLevelLowHz = 20.0, kLevelHighHz = 20000.0;

double clamp_or(double v, double lo, double hi, double fallback) noexcept SONORA_RT {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

double power_db(double p) noexcept SONORA_RT { return 10.0 * std::log10(p + kPowerFloor); }

}  // namespace

MatchParams sanitize_match(const MatchParams& p) noexcept SONORA_RT {
    const MatchParams d;
    MatchParams s;
    s.depth = clamp_or(p.depth, 0.0, 1.0, d.depth);
    s.range_db = clamp_or(p.range_db, kMatchMinRangeDb, kMatchMaxRangeDb, d.range_db);
    s.average_seconds = clamp_or(p.average_seconds, kMatchMinAverageSeconds, kMatchMaxAverageSeconds, d.average_seconds);
    s.update_seconds = clamp_or(p.update_seconds, kMatchMinUpdateSeconds, kMatchMaxUpdateSeconds, d.update_seconds);
    s.low_hz = clamp_or(p.low_hz, kMatchNoLowHz, kMatchNoHighHz, d.low_hz);
    s.high_hz = clamp_or(p.high_hz, kMatchNoLowHz, kMatchNoHighHz, d.high_hz);
    return s;
}

bool MatchEngine::build_tables(const MatchGridSpec& spec) {
    // Smoothing window per grid point, in analysis bins: [c - w, c + w) with
    // 2 w = max(c * (2^(s/2) - 2^(-s/2)), 20 Hz), s the grid's smoothing in
    // octaves there, at least the nearest bin.
    const double bin_hz = geo_.rate / geo_.analysis_n;
    const std::uint32_t last = geo_.analysis_n / 2;
    bin_lo_.assign(n_, 0);
    bin_hi_.assign(n_, 0);
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double c = grid_hz_[i];
        const double oct = c < spec.smooth_corner_hz ? spec.smooth_low_octaves : spec.smooth_octaves;
        const double half_rel = std::pow(2.0, 0.5 * oct) - std::pow(2.0, -0.5 * oct);
        const double w = 0.5 * std::max(c * half_rel, kMatchSmoothMinHz);
        auto lo = static_cast<std::int64_t>(std::ceil((c - w) / bin_hz));
        auto hi = static_cast<std::int64_t>(std::ceil((c + w) / bin_hz)) - 1;
        if (hi < lo) lo = hi = std::llround(c / bin_hz);
        lo = std::clamp<std::int64_t>(lo, 1, last);
        hi = std::clamp<std::int64_t>(hi, lo, last);
        bin_lo_[i] = static_cast<std::uint32_t>(lo);
        bin_hi_[i] = static_cast<std::uint32_t>(hi);
    }
    // Design grid: per FIR bin the grid segment, the position in it and the
    // fade. Held at the end values beyond the grid, then faded to 0 dB.
    const std::uint32_t half = geo_.taps / 2;
    bin_seg_.assign(half + 1, 0);
    bin_t_.assign(half + 1, 0.0);
    bin_fade_.assign(half + 1, 0.0);
    std::vector<double> lg(n_);
    for (std::uint32_t i = 0; i < n_; ++i) lg[i] = std::log(grid_hz_[i]);
    std::uint32_t seg = 0;
    for (std::uint32_t k = 0; k <= half; ++k) {
        const double f = std::max(k * geo_.rate / geo_.taps, 1.0);
        const double lf = std::log(f);
        if (lf <= lg[0]) {
            bin_seg_[k] = 0;
            bin_t_[k] = 0.0;
        } else if (lf >= lg[n_ - 1]) {
            bin_seg_[k] = n_ - 2;
            bin_t_[k] = 1.0;
        } else {
            while (seg + 2 < n_ && lf > lg[seg + 1]) ++seg;
            bin_seg_[k] = seg;
            bin_t_[k] = (lf - lg[seg]) / (lg[seg + 1] - lg[seg]);
        }
        const double below = std::log2(f / (spec.low_hz / kMatchFadeRatio));
        const double above = std::log2(spec.high_hz * kMatchFadeRatio / f);
        bin_fade_[k] = std::clamp(std::min(below, above) / kMatchFadeOctaves, 0.0, 1.0);
    }
    window_.assign(geo_.taps, 0.0);
    for (std::uint32_t m = 0; m < geo_.taps; ++m)
        window_[m] = 0.5 + 0.5 * std::cos(2.0 * kPi * (static_cast<double>(m) - half) / geo_.taps);
    build_level_tables(spec);
    return true;
}

// What the loudness is summed from: every grid point's share of the spectrum,
// and the bins beyond the grid in runs of a sixth of an octave, which the
// K-weighting is flat over within a fraction of a dB.
void MatchEngine::build_level_tables(const MatchGridSpec& spec) {
    dsp::BiquadCoeffs s1, s2;
    dsp::k_weighting(kLevelRate, s1, s2);
    const auto k_power = [&](double f) {
        const double at = std::min(f, kLevelMaxHz);
        return std::norm(dsp::response(s1, at, kLevelRate)) * std::norm(dsp::response(s2, at, kLevelRate));
    };
    const double bin_hz = geo_.rate / geo_.analysis_n;
    level_w_.assign(n_, 0.0);
    const double octaves = std::log2(spec.high_hz / spec.low_hz) / (n_ - 1);
    for (std::uint32_t i = 0; i < n_; ++i)
        level_w_[i] = grid_hz_[i] * std::log(2.0) * octaves / bin_hz * k_power(grid_hz_[i]);
    outside_bands_.clear();
    const auto last = static_cast<double>(geo_.analysis_n / 2);
    const auto add = [&](double from, double to, std::uint32_t zone) {
        const double top = std::min(to, last * bin_hz);
        for (double f = from; f < top;) {
            const double next = std::min(top, f * std::pow(2.0, 1.0 / 6.0));
            const auto lo = static_cast<std::uint32_t>(std::max(1.0, std::ceil(f / bin_hz)));
            const double end = std::ceil(next / bin_hz) - 1.0;
            if (end >= lo) outside_bands_.push_back({lo, static_cast<std::uint32_t>(end), zone, k_power(std::sqrt(f * next))});
            f = next;
        }
    };
    add(std::min(kLevelLowHz, spec.low_hz / kMatchFadeRatio), spec.low_hz / kMatchFadeRatio, 0);
    add(spec.low_hz / kMatchFadeRatio, spec.low_hz, 1);
    add(spec.high_hz, spec.high_hz * kMatchFadeRatio, 2);
    add(spec.high_hz * kMatchFadeRatio, kLevelHighHz, 3);
}

bool MatchEngine::prepare(double rate, std::uint32_t channels, const MatchGridSpec& spec) {
    if (channels < 1 || channels > 2 || !make_match_geometry(rate, geo_)) return false;
    if (!(spec.high_hz < 0.49 * rate) || !build_match_grid(spec, grid_hz_)) return false;
    spec_ = spec;
    channels_ = channels;
    n_ = static_cast<std::uint32_t>(grid_hz_.size());
    const std::uint32_t an = geo_.analysis_n;
    if (!ana_sf_.prepare(an / 2) || !des_sf_.prepare(geo_.taps / 2)) return false;
    ana_window_.assign(an, 0.0);
    double sw2 = 0.0;
    for (std::uint32_t i = 0; i < an; ++i) {
        ana_window_[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / an);  // periodic Hann
        sw2 += ana_window_[i] * ana_window_[i];
    }
    ana_scale_ = 2.0 / (an * sw2);  // a full-scale sine reads 0.5 in its bin
    ring_.assign(an, 0.0);
    avg_.assign(an / 2 + 1, 0.0);
    prefix_.assign(an / 2 + 2, 0.0);
    ana_z_.assign(an / 2, {});
    ana_tw_.assign(an / 2 + 1, {});
    for (std::uint32_t k = 0; k <= an / 2; ++k) ana_tw_[k] = std::polar(1.0, -2.0 * kPi * k / an);
    if (!build_tables(spec)) return false;
    des_z_.assign(geo_.taps / 2, {});
    des_tw_.assign(geo_.taps / 2 + 1, {});
    for (std::uint32_t k = 0; k <= geo_.taps / 2; ++k) des_tw_[k] = std::polar(1.0, -2.0 * kPi * k / geo_.taps);
    design_mag_.assign(geo_.taps / 2 + 1, 0.0);
    design_imp_.assign(geo_.taps, 0.0);
    design_h_.assign(geo_.taps, 0.0);
    for (auto* v : {&target_db_, &target_w_, &meas_lin_, &meas_db_, &raw_db_, &gain_db_, &applied_db_, &applied_meas_db_}) v->assign(n_, 0.0);
    std::fill(target_w_.begin(), target_w_.end(), 1.0);
    point_prefix_.assign(n_ + 1, 0.0);
    guard_half_ = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(0.5 * kMatchTonalGuardOctaves * spec.points_per_octave));
    has_target_ = false;
    cover_first_ = 0;
    cover_last_ = n_ - 1;
    cut_only_ = 0;
    while (cut_only_ < n_ && grid_hz_[cut_only_] < spec.cut_only_below_hz) ++cut_only_;
    makeup_db_ = applied_makeup_db_ = 0.0;
    prior_outside_ = {};
    smooth_points_ = std::max<std::uint32_t>(3, (n_ / std::max(1u, spec.smooth_divisor)) | 1u);
    for (auto& k : kernels_)
        if (!k.prepare(geo_.partition, geo_.taps)) return false;
    for (auto& per_kernel : conv_)
        for (auto& c : per_kernel)
            if (!c.prepare(geo_.partition, geo_.taps)) return false;
    out_a_.assign(geo_.partition, 0.0f);
    out_b_.assign(geo_.partition, 0.0f);
    mix_buf_.assign(geo_.partition, 0.0);
    fade_len_ = geo_.hop / 2;
    params_ = sanitize_match(params_);
    set_params(params_);
    // Both kernels start as the flat design: the unit impulse delayed by
    // taps / 2, so the latency is exact before any measurement exists.
    design_flat();
    for (auto& k : kernels_) k.set(design_h_.data(), geo_.taps);
    mix_ = 0.0;
    goal_ = 0;
    // A new configuration holds nothing: the owner of a saved measurement
    // hands it back with set_learned().
    held_ = hold_next_ = false;
    prior_lin_.assign(n_, 1.0);
    forget_measurement();
    reset();
    return true;
}

void MatchEngine::reset() noexcept SONORA_RT {
    for (auto& per_kernel : conv_)
        for (auto& c : per_kernel) c.reset();
    std::fill(ring_.begin(), ring_.end(), 0.0);
    ring_pos_ = ring_count_ = hop_count_ = chunk_fill_ = 0;
    frozen_ = false;
    // What was learned is not signal state, and the FIR in use was designed
    // from it: both stay. A job cut short here is done again: the design when
    // one can be made, the flat FIR otherwise.
    if (phase_ != Phase::Idle) {
        if (prior_frames_ + frames_ >= first_frames_) dirty_ = true;
        else flat_pending_ = true;
        // Cut short half way through the measurement: the last whole one.
        if (corrected_ && (phase_ == Phase::GainPoints || phase_ == Phase::GainGuard)) take_applied_measurement();
    }
    phase_ = Phase::Idle;
}

// The measurement so far, and the gains with it: flat at the next chunk (a
// flat design replaces the FIR in use there, not here on the caller's call).
void MatchEngine::forget_measurement() noexcept SONORA_RT {
    std::fill(avg_.begin(), avg_.end(), 0.0);
    std::fill(gain_db_.begin(), gain_db_.end(), 0.0);
    std::fill(meas_db_.begin(), meas_db_.end(), 0.0);
    outside_ = {};
    makeup_db_ = 0.0;
    hops_since_design_ = 0;
    frames_ = 0;
    prior_frames_ = learned_frames_ = 0;
    ref_ms_ = 0.0;
    held_ = hold_next_ = holding_ = corrected_ = false;
    phase_ = Phase::Idle;
    dirty_ = false;
    flat_pending_ = true;
}

void MatchEngine::restart_learn() noexcept SONORA_RT {
    forget_measurement();
    ++learn_gen_;
}

void MatchEngine::set_learned(const double* db, std::uint64_t frames, const double* outside) noexcept SONORA_RT {
    double mean = 0.0;
    for (std::uint32_t z = 0; z < kMatchOutsideZones; ++z) {
        const double v = outside != nullptr ? outside[z] : 0.0;
        outside_[z] = prior_outside_[z] = std::isfinite(v) ? std::clamp(v, 0.0, kMatchMaxOutside) : 0.0;
    }
    for (std::uint32_t i = 0; i < n_; ++i) {
        meas_db_[i] = std::isfinite(db[i]) ? std::clamp(db[i], -400.0, 400.0) : 0.0;
        prior_lin_[i] = std::pow(10.0, meas_db_[i] / 10.0);
        mean += prior_lin_[i];
    }
    // Mean 1 over the grid, whatever was handed in: only the shape is taken.
    mean = mean > 0.0 ? mean / n_ : 1.0;
    for (double& v : prior_lin_) v /= mean;
    // Never so light that a design could not be made from it alone.
    prior_frames_ = learned_frames_ = std::max(frames, first_frames_);
    std::fill(avg_.begin(), avg_.end(), 0.0);
    frames_ = 0;
    held_ = true;
    // Locked: held again as soon as the filter is this measurement's.
    hold_next_ = holding_ = corrected_ = false;
    hops_since_design_ = 0;
    phase_ = Phase::Idle;
    flat_pending_ = false;
    dirty_ = true;
    ++learn_gen_;
}

void MatchEngine::set_params(const MatchParams& p) noexcept SONORA_RT {
    const MatchParams s = sanitize_match(p);
    if (s.depth != params_.depth || s.range_db != params_.range_db || s.low_hz != params_.low_hz ||
        s.high_hz != params_.high_hz)
        dirty_ = true;
    const bool relearn = s.average_seconds != params_.average_seconds;
    params_ = s;
    const double per_second = geo_.rate / geo_.hop;
    first_frames_ = static_cast<std::uint64_t>(std::ceil(kMatchLearnMinSeconds * per_second));
    hold_frames_ = std::max(first_frames_, static_cast<std::uint64_t>(std::ceil(params_.average_seconds * per_second)));
    // The one control that says "measure again": how much to learn changed.
    // Locked, it only takes the new value: the lock is what the operator asked for.
    if (relearn && !lock_ && n_ != 0 && (held_ || frames_ != 0)) restart_learn();
    const double hops = std::round(params_.update_seconds * geo_.rate / geo_.hop);
    update_hops_ = static_cast<std::uint32_t>(std::max(1.0, hops));
}

void MatchEngine::set_level_neutral(bool on) noexcept SONORA_RT {
    if (on == level_neutral_) return;
    level_neutral_ = on;
    dirty_ = true;
}

void MatchEngine::set_target(const double* db, const double* weight, MatchCover cover) noexcept SONORA_RT {
    double mean = 0.0;
    cover_last_ = std::min(cover.last, n_ - 1);
    cover_first_ = std::min(cover.first, cover_last_);
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double w = weight != nullptr ? weight[i] : 1.0;
        const bool ok = std::isfinite(db[i]) && std::isfinite(w);
        target_db_[i] = ok ? std::clamp(db[i], -400.0, 400.0) : 0.0;
        target_w_[i] = ok ? std::clamp(w, 0.0, 1.0) : 0.0;
        if (i >= cover_first_ && i <= cover_last_) mean += std::pow(10.0, target_db_[i] / 10.0);
    }
    // The same level match as the measurement: equal mean power over the grid
    // (over what the target covers, which gain_finish() does to the other).
    const double off = power_db(mean / (cover_last_ - cover_first_ + 1));
    for (double& t : target_db_) t -= off;
    has_target_ = true;
    dirty_ = true;
}

void MatchEngine::clear_target() noexcept SONORA_RT {
    has_target_ = false;
    dirty_ = true;
}

void MatchEngine::process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT {
    const dsp::DenormalGuard guard;
    std::uint32_t done = 0;
    const std::uint32_t half = geo_.partition / 2;
    while (done < frames) {
        // Boundaries at the half and the whole partition: the engine's own work
        // runs on the half, away from the convolver's block transforms (they
        // run on the whole, when its 256 samples are in).
        const std::uint32_t to_boundary = chunk_fill_ < half ? half - chunk_fill_ : geo_.partition - chunk_fill_;
        const std::uint32_t len = std::min(frames - done, to_boundary);
        const float* ip[2] = {in[0] + done, in[channels_ - 1] + done};
        float* op[2] = {out[0] + done, out[channels_ - 1] + done};
        render_chunk(ip, op, len);
        done += len;
        chunk_fill_ += len;
        if (chunk_fill_ == half) step();
        if (chunk_fill_ == geo_.partition) chunk_fill_ = 0;
    }
}

void MatchEngine::render_chunk(const float* const* in, float* const* out, std::uint32_t len) noexcept SONORA_RT {
    // The analysis hears the mean of the channels (linked), before anything
    // is written to out (in may alias out).
    const std::uint32_t an = geo_.analysis_n;
    for (std::uint32_t i = 0; i < len; ++i) {
        double s = 0.0;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const float x = in[c][i];
            if (std::isfinite(x)) s += x;
        }
        ring_[ring_pos_] = s / channels_;
        ring_pos_ = ring_pos_ + 1 == an ? 0 : ring_pos_ + 1;
    }
    ring_count_ = std::min(an, ring_count_ + len);
    hop_count_ += len;
    // One crossfade weight per sample, shared by the channels.
    const double step_w = 1.0 / fade_len_;
    for (std::uint32_t i = 0; i < len; ++i) {
        if (fade_hold_ > 0) {
            --fade_hold_;
        } else if (mix_ < goal_) {
            mix_ = std::min(mix_ + step_w, 1.0);
        } else if (mix_ > goal_) {
            mix_ = std::max(mix_ - step_w, 0.0);
        }
        mix_buf_[i] = mix_;
    }
    for (std::uint32_t c = 0; c < channels_; ++c) {
        conv_[0][c].process(kernels_[0], in[c], out_a_.data(), len);
        conv_[1][c].process(kernels_[1], in[c], out_b_.data(), len);
        for (std::uint32_t i = 0; i < len; ++i) {
            const float a = out_a_[i], b = out_b_[i];
            out[c][i] = a + static_cast<float>(mix_buf_[i]) * (b - a);
        }
    }
}

void MatchEngine::step() noexcept SONORA_RT {
    if (phase_ == Phase::Idle) {
        if (held() && dirty_) {
            // Settled: the gains again from the measurement as it stands (a
            // new target, depth or range, or a restore), at once and without
            // waiting for signal.
            flat_pending_ = false;
            idx_ = 0;
            phase_ = Phase::GainFinish;
        } else if (flat_pending_) {
            flat_pending_ = false;
            measured_job_ = false;
            makeup_db_ = 0.0;
            idx_ = 0;
            phase_ = Phase::FirSpec;
        } else if (hop_count_ >= geo_.hop) {
            hop_count_ -= geo_.hop;
            // Locked, the hops still pass, so that unlocking finds no backlog.
            if (!holding_ && ring_count_ >= geo_.analysis_n) {
                // The frame is the newest analysis_n samples as of now: the
                // first slice (below) reads from the oldest, before the ring
                // overwrites any of it.
                frame_start_ = ring_pos_;
                idx_ = 0;
                ms_ = 0.0;
                phase_ = Phase::AnaPack;
            }
        }
        if (phase_ == Phase::Idle) return;
    }
    run_phase();
}

}  // namespace sonora::tonaltrim

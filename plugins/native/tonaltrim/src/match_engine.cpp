// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/match_engine.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/denormals.h"
#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

namespace {

constexpr double kPi = 3.14159265358979323846;
// A design whose gains moved less than this (and no setting changed) is not
// installed: it would swap an identical FIR.
constexpr double kApplyEpsilonDb = 0.005;
// Under this a bin's power is a floor, not a measurement (-200 dB).
constexpr double kPowerFloor = 1e-20;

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
    return s;
}

bool MatchEngine::build_tables(const MatchGridSpec& spec) {
    // Smoothing window per grid point, in analysis bins: [c - w, c + w) with
    // 2 w = max(c * (2^(1/96) - 2^(-1/96)), 10 Hz), at least the nearest bin.
    const double bin_hz = geo_.rate / geo_.analysis_n;
    const std::uint32_t last = geo_.analysis_n / 2;
    bin_lo_.assign(n_, 0);
    bin_hi_.assign(n_, 0);
    const double half_rel = std::pow(2.0, 0.5 * kMatchSmoothOctaves) - std::pow(2.0, -0.5 * kMatchSmoothOctaves);
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double c = grid_hz_[i];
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
    return true;
}

bool MatchEngine::prepare(double rate, std::uint32_t channels, const MatchGridSpec& spec) {
    if (channels < 1 || channels > 2 || !make_match_geometry(rate, geo_)) return false;
    if (!(spec.high_hz < 0.49 * rate) || !build_match_grid(spec, grid_hz_)) return false;
    spec_ = spec;
    channels_ = channels;
    n_ = static_cast<std::uint32_t>(grid_hz_.size());
    const std::uint32_t an = geo_.analysis_n;
    if (!ana_fft_.prepare(an) || !design_fft_.prepare(geo_.taps)) return false;
    ana_window_.assign(an, 0.0);
    double sw2 = 0.0;
    for (std::uint32_t i = 0; i < an; ++i) {
        ana_window_[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / an);  // periodic Hann
        sw2 += ana_window_[i] * ana_window_[i];
    }
    ana_scale_ = 2.0 / (an * sw2);  // a full-scale sine reads 0.5 in its bin
    ana_buf_.assign(an, 0.0);
    ring_.assign(an, 0.0);
    avg_.assign(an / 2 + 1, 0.0);
    prefix_.assign(an / 2 + 2, 0.0);
    ana_spec_.assign(an / 2 + 1, {});
    if (!build_tables(spec)) return false;
    design_spec_.assign(geo_.taps / 2 + 1, {});
    design_imp_.assign(geo_.taps, 0.0);
    design_h_.assign(geo_.taps, 0.0);
    for (auto* v : {&target_db_, &target_w_, &meas_lin_, &meas_db_, &raw_db_, &gain_db_, &applied_db_}) v->assign(n_, 0.0);
    std::fill(target_w_.begin(), target_w_.end(), 1.0);
    point_prefix_.assign(n_ + 1, 0.0);
    guard_half_ = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(0.5 * kMatchTonalGuardOctaves * spec.points_per_octave));
    has_target_ = false;
    smooth_points_ = std::max<std::uint32_t>(3, (n_ / kMatchSmoothPointsDivisor) | 1u);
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
    design_fir();
    for (auto& k : kernels_) k.set(design_h_.data(), geo_.taps);
    mix_ = 0.0;
    goal_ = 0;
    reset();
    return true;
}

void MatchEngine::reset() noexcept SONORA_RT {
    for (auto& per_kernel : conv_)
        for (auto& c : per_kernel) c.reset();
    std::fill(ring_.begin(), ring_.end(), 0.0);
    std::fill(avg_.begin(), avg_.end(), 0.0);
    std::fill(gain_db_.begin(), gain_db_.end(), 0.0);
    std::fill(meas_db_.begin(), meas_db_.end(), 0.0);
    ring_pos_ = ring_count_ = hop_count_ = chunk_fill_ = hops_since_design_ = 0;
    frames_ = 0;
    frozen_ = false;
    stage_ = Stage::Idle;
    dirty_ = false;
    // The FIR in use may hold the old gains: a flat design replaces it at the
    // next chunk instead of redesigning here, on the caller's call.
    flat_pending_ = true;
}

void MatchEngine::set_params(const MatchParams& p) noexcept SONORA_RT {
    const MatchParams s = sanitize_match(p);
    if (s.depth != params_.depth || s.range_db != params_.range_db) dirty_ = true;
    params_ = s;
    avg_alpha_ = geo_.hop / (params_.average_seconds * geo_.rate);
    const double hops = std::round(params_.update_seconds * geo_.rate / geo_.hop);
    update_hops_ = static_cast<std::uint32_t>(std::max(1.0, hops));
}

void MatchEngine::set_target(const double* db, const double* weight) noexcept SONORA_RT {
    double mean = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double w = weight != nullptr ? weight[i] : 1.0;
        const bool ok = std::isfinite(db[i]) && std::isfinite(w);
        target_db_[i] = ok ? std::clamp(db[i], -400.0, 400.0) : 0.0;
        target_w_[i] = ok ? std::clamp(w, 0.0, 1.0) : 0.0;
        mean += std::pow(10.0, target_db_[i] / 10.0);
    }
    // The same level match as the measurement: equal mean power over the grid.
    const double off = power_db(mean / n_);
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
    while (done < frames) {
        const std::uint32_t len = std::min(frames - done, geo_.partition - chunk_fill_);
        const float* ip[2] = {in[0] + done, in[channels_ - 1] + done};
        float* op[2] = {out[0] + done, out[channels_ - 1] + done};
        render_chunk(ip, op, len);
        done += len;
        chunk_fill_ += len;
        if (chunk_fill_ == geo_.partition) {
            chunk_fill_ = 0;
            step();
        }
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
    switch (stage_) {
        case Stage::Idle:
            if (flat_pending_) {
                flat_pending_ = false;
                stage_ = Stage::Design;
            } else if (hop_count_ >= geo_.hop) {
                on_hop();
            }
            break;
        case Stage::Gains:
            design_gains();
            break;
        case Stage::Design:
            design_fir();
            stage_ = Stage::Install;
            break;
        case Stage::Install:
            install();
            break;
    }
}

void MatchEngine::on_hop() noexcept SONORA_RT {
    hop_count_ -= geo_.hop;
    if (ring_count_ < geo_.analysis_n) return;
    analyse();
    if (frames_ == 0) return;
    if (!frozen_) ++hops_since_design_;
    // Frozen on silence: the average is not updated and no new design is
    // due, unless a setting changed.
    if (dirty_ || hops_since_design_ >= update_hops_) stage_ = Stage::Gains;
}

void MatchEngine::analyse() noexcept SONORA_RT {
    const std::uint32_t an = geo_.analysis_n;
    double ms = 0.0;
    for (std::uint32_t i = 0; i < an; ++i) {
        const double x = ring_[ring_pos_ + i < an ? ring_pos_ + i : ring_pos_ + i - an];
        ana_buf_[i] = x * ana_window_[i];
        ms += x * x;
    }
    frozen_ = ms / an < kSilencePower;
    if (frozen_) return;
    ana_fft_.forward(ana_buf_.data(), ana_spec_.data());
    ++frames_;
    // A running mean until the frame count reaches the time constant, then
    // the exponential one: the first frames are not pulled toward zero.
    const double alpha = std::max(avg_alpha_, 1.0 / static_cast<double>(frames_));
    for (std::uint32_t k = 0; k <= an / 2; ++k) avg_[k] += alpha * (std::norm(ana_spec_[k]) * ana_scale_ - avg_[k]);
}

void MatchEngine::design_gains() noexcept SONORA_RT {
    prefix_[0] = 0.0;
    for (std::uint32_t k = 0; k <= geo_.analysis_n / 2; ++k) prefix_[k + 1] = prefix_[k] + avg_[k];
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double cnt = static_cast<double>(bin_hi_[i] - bin_lo_[i] + 1);
        meas_lin_[i] = (prefix_[bin_hi_[i] + 1] - prefix_[bin_lo_[i]]) / cnt;
    }
    // The tonal guard: against the mean level of the octave around the point.
    point_prefix_[0] = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) point_prefix_[i + 1] = point_prefix_[i] + meas_lin_[i];
    double used_mean = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) {
        const std::uint32_t a = i > guard_half_ ? i - guard_half_ : 0;
        const std::uint32_t b = std::min(n_, i + guard_half_ + 1);
        const double coarse = power_db((point_prefix_[b] - point_prefix_[a]) / (b - a));
        const double dist = power_db(meas_lin_[i]) - coarse;
        const double keep = 1.0 / (1.0 + std::pow(std::fabs(dist) / kMatchTonalGuardDb, kMatchTonalGuardPower));
        meas_db_[i] = coarse + dist * keep;
        used_mean += std::pow(10.0, meas_db_[i] / 10.0);
    }
    const double off = power_db(used_mean / n_);
    for (std::uint32_t i = 0; i < n_; ++i) meas_db_[i] -= off;
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double d = has_target_ ? (target_db_[i] - meas_db_[i]) * target_w_[i] * params_.depth : 0.0;
        raw_db_[i] = std::clamp(d, -params_.range_db, params_.range_db);
    }
    // The short moving average of the offline design (edge values held).
    const std::int64_t h = smooth_points_ / 2;
    const auto last = static_cast<std::int64_t>(n_) - 1;
    for (std::int64_t i = 0; i <= last; ++i) {
        double acc = 0.0;
        for (std::int64_t j = -h; j <= h; ++j) acc += raw_db_[static_cast<std::size_t>(std::clamp<std::int64_t>(i + j, 0, last))];
        const double g = acc / smooth_points_;
        gain_db_[static_cast<std::size_t>(i)] = std::isfinite(g) ? g : 0.0;
    }
    // The request is consumed here: a setting changed while the chain runs
    // sets it again and gets its own design.
    const bool forced = dirty_;
    dirty_ = false;
    double moved = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) moved = std::max(moved, std::fabs(gain_db_[i] - applied_db_[i]));
    if (!forced && moved < kApplyEpsilonDb) {
        hops_since_design_ = 0;
        stage_ = Stage::Idle;
        return;
    }
    stage_ = Stage::Design;
}

void MatchEngine::design_fir() noexcept SONORA_RT {
    const std::uint32_t half = geo_.taps / 2;
    constexpr double kLn10Over20 = 0.11512925464970229;
    for (std::uint32_t k = 0; k <= half; ++k) {
        const std::uint32_t s = bin_seg_[k];
        const double t = bin_t_[k];
        const double g = (gain_db_[s] * (1.0 - t) + gain_db_[s + 1] * t) * bin_fade_[k];
        design_spec_[k] = {std::exp(g * kLn10Over20), 0.0};
    }
    design_fft_.inverse(design_spec_.data(), design_imp_.data());
    // Zero phase around 0, taken circularly, windowed and centred: delayed by
    // taps / 2 exactly, linear phase.
    for (std::uint32_t m = 0; m < geo_.taps; ++m) design_h_[m] = design_imp_[(m + half) % geo_.taps] * window_[m];
}

void MatchEngine::install() noexcept SONORA_RT {
    if (mix_ != static_cast<double>(goal_)) return;  // a fade is still running: next chunk
    const std::uint32_t idle = 1 - goal_;
    if (kernels_[idle].set(design_h_.data(), geo_.taps)) {
        applied_db_ = gain_db_;  // same size: no allocation
        goal_ = idle;
        // The new kernel's tail is whole one partition after it was set.
        fade_hold_ = geo_.partition;
        ++designs_;
    }
    hops_since_design_ = 0;
    stage_ = Stage::Idle;
}

}  // namespace sonora::tonaltrim

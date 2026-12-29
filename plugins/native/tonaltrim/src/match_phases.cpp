// SPDX-License-Identifier: GPL-3.0-or-later
//
// The slices of the Match engine's background job (match_engine.h): analysis,
// gains, FIR design, kernel install, one phase per call and at most
// slice_ work units each (about 15-25 us on the reference machine's class,
// estimated: the bench measures it). All real transforms are the standard
// "real FFT through one complex FFT of half the size" (E. O. Brigham, The Fast
// Fourier Transform and its Applications, 1988, section 9-3; the same trick as
// dsp::RealFft), written out here only so that it can be paused.
#include <algorithm>
#include <cmath>

#include "sonora/tonaltrim/config.h"
#include "sonora/tonaltrim/match_engine.h"

namespace sonora::tonaltrim {

namespace {

// A design whose gains moved less than this (and no setting changed) is not
// installed: it would swap an identical FIR.
constexpr double kApplyEpsilonDb = 0.005;  // kMatchSettledStepDb once settled
constexpr double kPowerFloor = 1e-20;
constexpr double kLn10Over20 = 0.11512925464970229;
// Per step: bins of the average update, points of the guard, bins of the
// magnitudes, partitions of the kernel; as fractions of the slice's units.
constexpr std::uint32_t kPackPairsDiv = 2, kGuardDiv = 40, kMagDiv = 8, kPartsDiv = 1024;

double power_db(double p) noexcept SONORA_RT { return 10.0 * std::log10(p + kPowerFloor); }

// end of a slice [from, from + per) clamped to `limit`, without overflow.
std::uint32_t slice_end(std::uint32_t from, std::uint32_t per, std::uint32_t limit) noexcept SONORA_RT {
    return limit - from > per ? from + per : limit;
}

}  // namespace

void MatchEngine::run_phase() noexcept SONORA_RT {
    switch (phase_) {
        case Phase::Idle: break;
        case Phase::AnaPack: ana_pack(); break;
        case Phase::AnaFft: ana_fft(); break;
        case Phase::AnaPost: ana_post(); break;
        case Phase::GainPrefix: gain_prefix(); break;
        case Phase::GainPoints: gain_points(); break;
        case Phase::GainGuard: gain_guard(); break;
        case Phase::GainFinish: gain_finish(); break;
        case Phase::GainLevel: gain_level(); break;
        case Phase::FirSpec: fir_spec(); break;
        case Phase::FirPre: fir_pre(); break;
        case Phase::FirFft: fir_fft(); break;
        case Phase::FirUnpack: fir_unpack(); break;
        case Phase::KernelBegin: kernel_begin(); break;
        case Phase::KernelParts: kernel_parts(); break;
    }
}

// Even samples as real parts, odd as imaginary, Hann windowed; the energy of
// the frame decides whether it is silence.
void MatchEngine::ana_pack() noexcept SONORA_RT {
    const std::uint32_t an = geo_.analysis_n, m = an / 2;
    const std::uint32_t end = slice_end(idx_, slice_ / kPackPairsDiv, m);
    for (std::uint32_t i = idx_; i < end; ++i) {
        std::uint32_t p = frame_start_ + 2 * i;
        if (p >= an) p -= an;
        const std::uint32_t q = p + 1 == an ? 0 : p + 1;
        const double x0 = ring_[p], x1 = ring_[q];
        ms_ += x0 * x0 + x1 * x1;
        ana_z_[i] = {x0 * ana_window_[2 * i], x1 * ana_window_[2 * i + 1]};
    }
    idx_ = end;
    if (end < m) return;
    // Not learned from: silence, and a frame far under the loudest so far (a
    // rest, hiss, a tail), which would otherwise count toward the hold.
    const double ms = ms_ / an;
    frozen_ = ms < kSilencePower || ms < ref_ms_ * kMatchGateRatio;
    if (frozen_) {
        phase_ = Phase::Idle;
        return;
    }
    if (frames_ != 0 && ms * kMatchGateRatio > ref_ms_) {
        // Everything heard so far was that far under this frame: it was the
        // rest before the music. What was heard is dropped; a restored
        // measurement stays, and without one the FIR goes back to flat.
        std::fill(avg_.begin(), avg_.end(), 0.0);
        frames_ = 0;
        hops_since_design_ = 0;
        if (prior_frames_ == 0) {
            std::fill(gain_db_.begin(), gain_db_.end(), 0.0);
            makeup_db_ = 0.0;
            if (held_) ++learn_gen_;
            held_ = corrected_ = false;
            flat_pending_ = true;
        }
    }
    ref_ms_ = std::max(ref_ms_, ms);
    ana_sf_.begin();
    phase_ = Phase::AnaFft;
}

void MatchEngine::ana_fft() noexcept SONORA_RT {
    if (!ana_sf_.step(ana_z_.data(), slice_)) return;
    idx_ = 0;
    // The running mean of every frame learned from: the hold comes before
    // any frame would have to be forgotten, so no frame weighs more than
    // another and a short `average_seconds` does not mean a short memory.
    ana_alpha_ = 1.0 / static_cast<double>(frames_ + 1);
    phase_ = Phase::AnaPost;
}

// X[k] = Xe[k] + W^k Xo[k] from Z = FFT(even + j odd), k = 0 .. m, then the
// bin's power into the long-term average.
void MatchEngine::ana_post() noexcept SONORA_RT {
    const std::uint32_t m = geo_.analysis_n / 2;
    const std::uint32_t end = slice_end(idx_, slice_, m + 1);
    for (std::uint32_t k = idx_; k < end; ++k) {
        const std::complex<double> zk = ana_z_[k == m ? 0 : k];
        const std::complex<double> zm = ana_z_[k == 0 ? 0 : m - k];
        const double cr = zm.real(), ci = -zm.imag();  // conj(Z[m - k])
        const double er = 0.5 * (zk.real() + cr), ei = 0.5 * (zk.imag() + ci);
        const double dr = zk.real() - cr, di = zk.imag() - ci;
        const double or_ = 0.5 * di, oi = -0.5 * dr;  // (Z - conj) / (2j)
        const double w_r = ana_tw_[k].real(), w_i = ana_tw_[k].imag();
        const double xr = er + w_r * or_ - w_i * oi, xi = ei + w_r * oi + w_i * or_;
        avg_[k] += ana_alpha_ * ((xr * xr + xi * xi) * ana_scale_ - avg_[k]);
    }
    idx_ = end;
    if (end <= m) return;
    ++frames_;
    ++hops_since_design_;
    // Frozen frames never get here: on silence nothing is learned and no
    // design is due. Nothing is designed either before the minimum has been
    // learned (a pending change of setting waits with it); the design that
    // reaches the hold is the last one from the signal.
    idx_ = 0;
    const std::uint64_t total = prior_frames_ + frames_;
    const bool due = !holding_ && total >= first_frames_ && (dirty_ || hops_since_design_ >= update_hops_);
    if (due) {
        hold_next_ = total >= hold_frames_;
        learned_frames_ = total;
        const double measured = static_cast<double>(total) * geo_.hop / geo_.rate;
        guard_mix_ = std::clamp((kMatchGuardOffSeconds - measured) / (kMatchGuardOffSeconds - kMatchGuardFullSeconds), 0.0, 1.0);
    }
    phase_ = due ? Phase::GainPrefix : Phase::Idle;
}

void MatchEngine::gain_prefix() noexcept SONORA_RT {
    prefix_[0] = 0.0;
    for (std::uint32_t k = 0; k <= geo_.analysis_n / 2; ++k) prefix_[k + 1] = prefix_[k] + avg_[k];
    phase_ = Phase::GainPoints;
}

// The K-weighted power outside the grid, zone by zone, against that inside it:
// from the bins heard, then with a restored measurement by its frames.
void MatchEngine::measure_outside() noexcept SONORA_RT {
    double inside = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) inside += meas_lin_[i] * level_w_[i];
    Outside heard{};
    for (const OutsideBand& b : outside_bands_) heard[b.zone] += (prefix_[b.hi + 1] - prefix_[b.lo]) * b.k;
    const double a = static_cast<double>(prior_frames_) / static_cast<double>(prior_frames_ + frames_);
    for (std::uint32_t z = 0; z < kMatchOutsideZones; ++z) {
        const double r = inside > 0.0 ? std::clamp(heard[z] / inside, 0.0, kMatchMaxOutside) : 0.0;
        outside_[z] = a * prior_outside_[z] + (1.0 - a) * r;
    }
}

void MatchEngine::gain_points() noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double cnt = static_cast<double>(bin_hi_[i] - bin_lo_[i] + 1);
        meas_lin_[i] = (prefix_[bin_hi_[i] + 1] - prefix_[bin_lo_[i]]) / cnt;
    }
    measure_outside();
    if (prior_frames_ != 0) {
        // A restored measurement and what was heard since, each by its
        // frames; the restored shape at the level of what was heard.
        double level = 0.0;
        for (std::uint32_t i = 0; i < n_; ++i) level += meas_lin_[i];
        level /= n_;
        const double a = static_cast<double>(prior_frames_) / static_cast<double>(prior_frames_ + frames_);
        for (std::uint32_t i = 0; i < n_; ++i) meas_lin_[i] = a * prior_lin_[i] * level + (1.0 - a) * meas_lin_[i];
    }
    point_prefix_[0] = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) point_prefix_[i + 1] = point_prefix_[i] + meas_lin_[i];
    used_mean_ = 0.0;
    idx_ = 0;
    phase_ = Phase::GainGuard;
}

// The tonal guard (match_geometry.h): against the mean level of the octave
// around the point, for its share guard_mix_ (none on a long measurement:
// the point is then its own level, as tools/timbre_match.py takes it). Then
// the level match, the script's normalise(): mean POWER over the grid = 0 dB.
void MatchEngine::gain_guard() noexcept SONORA_RT {
    const std::uint32_t end = slice_end(idx_, slice_ / kGuardDiv + 1, n_);
    for (std::uint32_t i = idx_; i < end; ++i) {
        const std::uint32_t a = i > guard_half_ ? i - guard_half_ : 0;
        const std::uint32_t b = std::min(n_, i + guard_half_ + 1);
        const double coarse = power_db((point_prefix_[b] - point_prefix_[a]) / (b - a));
        const double dist = power_db(meas_lin_[i]) - coarse;
        const double keep = 1.0 / (1.0 + std::pow(std::fabs(dist) / kMatchTonalGuardDb, kMatchTonalGuardPower));
        meas_db_[i] = coarse + dist * (1.0 - guard_mix_ * (1.0 - keep));
        used_mean_ += std::pow(10.0, meas_db_[i] / 10.0);
    }
    idx_ = end;
    if (end < n_) return;
    const double off = power_db(used_mean_ / n_);
    for (std::uint32_t i = 0; i < n_; ++i) meas_db_[i] -= off;
    if (hold_next_) {
        hold_next_ = false;
        held_ = true;
        ++learn_gen_;
    }
    phase_ = Phase::GainFinish;
}

// From the level-matched measurement alone, so that a held one is designed
// from again whenever a setting changes.
void MatchEngine::gain_finish() noexcept SONORA_RT {
    // Where the two levels meet. By power, a target that covers part of the
    // band is matched on that part: over the whole band, what the track has
    // elsewhere became a cut of every point (review 2026-12-27: 8 to 12 dB with
    // a reference up to 1 kHz). By dB (MatchGridSpec::level_by_db), the weights
    // already leave out what the target does not cover.
    double shift = 0.0;
    if (has_target_ && spec_.level_by_db) {
        double sum = 0.0, weights = 0.0;
        for (std::uint32_t i = 0; i < n_; ++i) {
            sum += (meas_db_[i] - target_db_[i]) * target_w_[i];
            weights += target_w_[i];
        }
        shift = weights > 0.0 ? sum / weights : 0.0;
    } else if (has_target_ && (cover_first_ != 0 || cover_last_ != n_ - 1)) {
        double sum = 0.0;
        for (std::uint32_t i = cover_first_; i <= cover_last_; ++i) sum += std::pow(10.0, meas_db_[i] / 10.0);
        shift = power_db(sum / (cover_last_ - cover_first_ + 1));
    }
    for (std::uint32_t i = 0; i < n_; ++i) {
        const double d = has_target_ ? (target_db_[i] - (meas_db_[i] - shift)) * target_w_[i] * params_.depth : 0.0;
        raw_db_[i] = std::clamp(d, -params_.range_db, i < cut_only_ ? 0.0 : params_.range_db);
    }
    // The short moving average of the offline design (edge values held).
    const std::int64_t h = smooth_points_ / 2;
    const auto last = static_cast<std::int64_t>(n_) - 1;
    for (std::int64_t i = 0; i <= last; ++i) {
        double acc = 0.0;
        for (std::int64_t j = -h; j <= h; ++j) acc += raw_db_[static_cast<std::size_t>(std::clamp<std::int64_t>(i + j, 0, last))];
        const double g = acc / smooth_points_;
        const double safe = std::isfinite(g) ? g : 0.0;
        // Again after the average, which reaches over the edge of the band
        // that is only cut.
        const auto at = static_cast<std::uint32_t>(i);
        gain_db_[at] = (at < cut_only_ ? std::min(safe, 0.0) : safe) * cut_weight(at);
    }
    // The request is consumed here: a setting changed while the job runs sets
    // it again and gets its own design.
    // The first correction a lock waits for goes in however small it is.
    const bool forced = dirty_ || (lock_ && !corrected_);
    dirty_ = false;
    measured_job_ = true;
    double moved = 0.0;
    for (std::uint32_t i = 0; i < n_; ++i) moved = std::max(moved, std::fabs(gain_db_[i] - applied_db_[i]));
    if (!forced && moved < (held_ ? kMatchSettledStepDb : kApplyEpsilonDb)) {
        hops_since_design_ = 0;
        phase_ = Phase::Idle;
        return;
    }
    idx_ = 0;
    makeup_db_ = 0.0;
    level_in_ = level_out_ = 0.0;
    phase_ = level_neutral_ ? Phase::GainLevel : Phase::FirSpec;
}

// Low cut and High cut: 1 inside, to 0 over half an octave outside. Exactly 1
// everywhere at the defaults, whatever the grid's end points round to.
double MatchEngine::cut_weight(std::uint32_t point) const noexcept SONORA_RT {
    const double f = grid_hz_[point];
    double outside = 0.0;  // octaves
    if (params_.low_hz > kMatchNoLowHz && f < params_.low_hz) outside = std::log2(params_.low_hz / f);
    if (params_.high_hz < kMatchNoHighHz && f > params_.high_hz) outside = std::log2(f / params_.high_hz);
    return std::clamp(1.0 - outside / kMatchFadeOctaves, 0.0, 1.0);
}

// The gain that gives back what the curve takes, or takes what it adds: the
// measured spectrum's K-weighted power with and without it. In a fade the
// curve is on average half its edge; beyond, it does nothing.
void MatchEngine::gain_level() noexcept SONORA_RT {
    const std::uint32_t end = slice_end(idx_, slice_ / kGuardDiv + 1, n_);
    for (std::uint32_t i = idx_; i < end; ++i) {
        const double p = std::pow(10.0, meas_db_[i] / 10.0) * level_w_[i];
        level_in_ += p;
        level_out_ += p * std::exp(2.0 * kLn10Over20 * gain_db_[i]);
    }
    idx_ = end;
    if (end < n_) return;
    const double edge[kMatchOutsideZones] = {0.0, 0.5 * gain_db_[0], 0.5 * gain_db_[n_ - 1], 0.0};
    const double inside = level_in_;
    for (std::uint32_t z = 0; z < kMatchOutsideZones; ++z) {
        level_in_ += inside * outside_[z];
        level_out_ += inside * outside_[z] * std::exp(2.0 * kLn10Over20 * edge[z]);
    }
    const double db = level_in_ > 0.0 && level_out_ > 0.0 ? 10.0 * std::log10(level_in_ / level_out_) : 0.0;
    makeup_db_ = std::isfinite(db) ? std::clamp(db, -kMatchMaxRangeDb, kMatchMaxRangeDb) : 0.0;
    idx_ = 0;
    phase_ = Phase::FirSpec;
}

// The magnitude at every FIR bin: the gain curve interpolated in log
// frequency, held at the ends, faded to 0 dB beyond the band.
void MatchEngine::fir_spec() noexcept SONORA_RT {
    const std::uint32_t half = geo_.taps / 2;
    const std::uint32_t end = slice_end(idx_, slice_ / kMagDiv, half + 1);
    for (std::uint32_t k = idx_; k < end; ++k) {
        const std::uint32_t s = bin_seg_[k];
        const double t = bin_t_[k];
        const double g = (gain_db_[s] * (1.0 - t) + gain_db_[s + 1] * t) * bin_fade_[k];
        design_mag_[k] = std::exp((g + makeup_db_) * kLn10Over20);
    }
    idx_ = end;
    if (end > half) phase_ = Phase::FirPre;
}

// The inverse real FFT of the (real, even) magnitudes as the forward complex
// FFT of the conjugate (IFFT(Z) = conj(FFT(conj Z)) / m): Z[k] = Xe + j Xo with
// Xe = (X[k] + X[m-k]) / 2 and Xo = (X[k] - X[m-k]) / 2 * W^-k.
void MatchEngine::fir_pre() noexcept SONORA_RT {
    const std::uint32_t m = geo_.taps / 2;
    for (std::uint32_t k = 0; k < m; ++k) {
        const double xe = 0.5 * (design_mag_[k] + design_mag_[m - k]);
        const double xo = 0.5 * (design_mag_[k] - design_mag_[m - k]);
        const double or_ = xo * des_tw_[k].real(), oi = -xo * des_tw_[k].imag();  // xo * W^-k = xo * conj(W^k)
        des_z_[k] = {xe - oi, -(or_)};                                             // conj(xe + j (or_ + j oi))
    }
    des_sf_.begin();
    phase_ = Phase::FirFft;
}

void MatchEngine::fir_fft() noexcept SONORA_RT {
    if (des_sf_.step(des_z_.data(), slice_)) phase_ = Phase::FirUnpack;
}

// conj(R) / m are the even and odd samples; zero phase around 0 taken
// circularly, windowed and centred: delayed by taps / 2 exactly, linear phase.
void MatchEngine::fir_unpack() noexcept SONORA_RT {
    const std::uint32_t m = geo_.taps / 2, half = geo_.taps / 2;
    const double inv = 1.0 / m;
    for (std::uint32_t i = 0; i < m; ++i) {
        design_imp_[2 * i] = des_z_[i].real() * inv;
        design_imp_[2 * i + 1] = -des_z_[i].imag() * inv;
    }
    for (std::uint32_t i = 0; i < geo_.taps; ++i) design_h_[i] = design_imp_[(i + half) % geo_.taps] * window_[i];
    phase_ = Phase::KernelBegin;
}

void MatchEngine::kernel_begin() noexcept SONORA_RT {
    if (mix_ != static_cast<double>(goal_)) return;  // a fade is still running: next step
    if (!kernels_[1 - goal_].begin_set(design_h_.data(), geo_.taps)) {
        hops_since_design_ = 0;
        phase_ = Phase::Idle;
        return;
    }
    idx_ = 0;
    phase_ = Phase::KernelParts;
}

// A few partitions per step into the kernel whose weight is 0; the fade to it
// starts when the last is in (one partition later its tail is whole).
void MatchEngine::kernel_parts() noexcept SONORA_RT {
    const std::uint32_t idle = 1 - goal_;
    const std::uint32_t parts = kernels_[idle].tail_partitions();
    const std::uint32_t end = slice_end(idx_, std::max<std::uint32_t>(1, slice_ / kPartsDiv), parts);
    for (std::uint32_t i = idx_; i < end; ++i) kernels_[idle].set_partition(design_h_.data(), i);
    idx_ = end;
    if (end < parts) return;
    applied_db_ = gain_db_;  // same size: no allocation
    applied_makeup_db_ = makeup_db_;
    goal_ = idle;
    fade_hold_ = geo_.partition;
    ++designs_;
    hops_since_design_ = 0;
    phase_ = Phase::Idle;
    if (!measured_job_) return;
    keep_applied_measurement();
    if (lock_ && !holding_) hold_correction();
}

void MatchEngine::design_flat() noexcept {
    // The gains are 0 here (prepare): run the FIR phases whole, unsliced.
    const std::uint32_t keep = slice_;
    slice_ = 0xFFFFFFFFu;
    idx_ = 0;
    phase_ = Phase::FirSpec;
    while (phase_ != Phase::KernelBegin) run_phase();
    phase_ = Phase::Idle;
    slice_ = keep;
}

}  // namespace sonora::tonaltrim

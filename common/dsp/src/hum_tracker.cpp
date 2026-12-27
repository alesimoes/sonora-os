// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/hum_tracker.h"

#include <algorithm>
#include <cmath>

namespace sonora::dsp {

namespace {

constexpr double kTwoPi = 6.283185307179586476925287;
constexpr double kMaxAccel = 1e-3;
// Process noise of the phase-error model: jerk (change of acceleration per
// cycle, in cycles per cycle^3) as a spectral density, so that the standard
// deviation of the acceleration's change in one cycle is sqrt(kJerk).
constexpr double kJerk = 1e-11;
// The phase fit's own variance is a lower bound (non-Gaussian bursts); scaled
// up, with a floor for the grid interpolation's and the table's errors.
constexpr double kRInflate = 4.0, kRFloor = 1e-10, kRInnov = 0.7;
// What share of the phase error is moved into the accumulator each cycle.
// The loop is marginal in the kick: 0.1 rang (a 0.03 Hz swing of f0 every 0.3 s,
// at 50 Hz drifting 0.1 Hz/s) for some job schedules (5, 8, 16 jobs a block)
// and not others, 0.2 in most, 0.03 for 30 jobs a block. Over kick 0.03 to 0.045
// and settle boost 3 to 6, the 0.035 to 0.045 by 4 to 6 block held in every
// schedule (2 to 30 jobs a block) and every static offset tried.
constexpr double kKick = 0.04;
constexpr double kMaxOffsetHz = 1.0;
constexpr double kSettleBoost = 4.0;  // see kSettleCycles (hum_acquire.cpp)
// A cycle whose mean scatter is more than this many times the template's is
// disturbed (a pick); after this many in a row it is taken as the new normal.
constexpr double kDisturbed = 6.0;
constexpr std::uint32_t kMaxSkipped = 30;
constexpr double kHuber = 3.0;
constexpr double kCauchy = 2.5;
// Confidence ramp, in signal-to-scatter ratio of the template: below kSnrLo a
// harmonic is treated as not hum at all, above kSnrHi it is trusted fully.
// A template built from noise alone has an exponential ratio of mean 2, so
// kSnrLo = 12 admits a stray harmonic one time in 400.
constexpr double kSnrLo = 12.0, kSnrHi = 60.0;
// While held: the spread follows the signal in about 20 cycles (a third of a
// second), so that a guitar coming in stops steering the loop at once, and one
// cycle can move the share of the template found by no more than this many
// times the template.
constexpr double kHoldNoiseAlpha = 0.05, kHoldMaxShare = 4.0;
constexpr std::uint32_t kLagrangeTaps = 8;
constexpr std::uint32_t kResampleParts = 4;
constexpr std::uint32_t kStepsPerChannel = kResampleParts + 1;

inline double smoothstep01(double t) noexcept {
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    return t * t * (3.0 - 2.0 * t);
}

std::uint32_t pow2_at_least(std::uint32_t v) noexcept {
    std::uint32_t p = 1;
    while (p < v) p <<= 1;
    return p;
}

}  // namespace

bool HumTracker::prepare(double sample_rate, std::uint32_t channels) {
    if (channels == 0 || channels > kHumMaxChannels || sample_rate < 8000.0) return false;
    fs_ = sample_rate;
    ch_ = channels;
    // One cycle of the lowest mains (49 Hz) has fs / 49 samples; a grid of at
    // least that many points holds every frequency up to Nyquist.
    const auto cycle = static_cast<std::uint32_t>(std::ceil(sample_rate / 48.5));
    grid_ = pow2_at_least(cycle);
    if (!fft_.prepare(grid_)) return false;
    grid_buf_.assign(grid_, 0.0);
    spec_.assign(grid_ / 2 + 1, {0.0, 0.0});
    const std::uint32_t ring = pow2_at_least(12 * cycle);
    ring_mask_ = ring - 1;
    for (auto& r : ring_x_) r.assign(ring, 0.0f);
    ring_ph_.assign(ring, 0.0);
    acq_.assign(static_cast<std::size_t>(kHumAcqCycles) * ch_ * kHumAcqHarmonics, {0.0, 0.0});
    scan_score_.assign(kHumAcqCandidates, 0.0);
    reset(60.0);
    return true;
}

void HumTracker::reset(double nominal_hz) noexcept {
    nominal_ = nominal_hz;
    f_int_ = nominal_hz;
    dphi_ = nominal_hz / fs_;
    cum_ = 0.0;
    write_ = 0;
    cur_cycle_ = 0;
    cycle_first_ = 0;
    partial_ = true;
    q_head_ = q_len_ = stage_ = 0;
    count_ = dropped_ = generation_ = 0;
    nlim_ = 3;
    sig2_ = 0.01;
    coherence_ = 0.0;
    state_ = HumState::Collecting;
    acq_n_ = scan_j_ = poor_ = 0;
    scan_done_ = false;
    acq_score_ = acq_delta_ = 0.0;
    tracking_ = false;
    disturbed_ = false;
    theta_used_ = coh_num_ = coh_den_ = 0.0;
    th_ = v_ = a_ = stamp_ = 0.0;
    skipped_ = 0;
    last_c0_ = 0;
    for (std::uint32_t c = 0; c < kHumMaxChannels; ++c) {
        for (std::uint32_t n = 0; n <= kHumMaxHarmonics; ++n) {
            x_[c][n] = tmpl_[c][n] = {0.0, 0.0};
            scatter_[c][n] = 0.0;
            gain_[c][n] = 0.0;
            seen_[c][n] = 0;
            noise_[c][n] = 0.0;
            present_[c][n] = 1.0;
        }
    }
    // The rings are not cleared: nothing reads a sample the new run has not
    // written (the first, partial cycle is dropped and a cycle is analysed
    // only once it is whole), and a reset on the audio thread, at a Mains
    // change, stays a few hundred stores instead of clearing about 0.5 MB.
}

double HumTracker::phase_error() const noexcept { return std::sqrt(sig2_); }

bool HumTracker::locked() const noexcept {
    return count_ > 40 && sig2_ < 0.003 * 0.003 && locked_harmonics(kHumMaxHarmonics) >= 3;
}

std::uint32_t HumTracker::locked_harmonics(std::uint32_t max_n) const noexcept {
    const std::uint32_t top = max_n < kHumMaxHarmonics ? max_n : kHumMaxHarmonics;
    std::uint32_t k = 0;
    for (std::uint32_t n = 1; n <= top; ++n) {
        double g = 0.0;
        for (std::uint32_t c = 0; c < ch_; ++c) g = std::max(g, gain_[c][n]);
        if (g > 0.5) ++k;
    }
    return k;
}

void HumTracker::enqueue(const Cycle& cy) noexcept {
    if (q_len_ == kQueue) {
        ++dropped_;
        return;
    }
    queue_[(q_head_ + q_len_) % kQueue] = cy;
    ++q_len_;
}

void HumTracker::push(const float* const* x, std::uint32_t frames) noexcept {
    for (std::uint32_t i = 0; i < frames; ++i) {
        const std::uint64_t idx = write_ + i;
        const double ph = cum_ + static_cast<double>(i) * dphi_;
        const auto cyc = static_cast<std::int64_t>(std::floor(ph));
        if (cyc != cur_cycle_) {
            // The cycle that just ended is whole when it began on a boundary
            // we saw: the first one after reset() began mid-cycle.
            if (!partial_ && cycle_first_ >= 4) enqueue({cycle_first_, idx - 1, static_cast<double>(cur_cycle_)});
            partial_ = false;
            cycle_first_ = idx;
            cur_cycle_ = cyc;
        }
        const std::uint64_t slot = idx & ring_mask_;
        ring_ph_[slot] = ph;
        for (std::uint32_t c = 0; c < ch_; ++c) ring_x_[c][slot] = x[c][i];
    }
    write_ += frames;
    cum_ += static_cast<double>(frames) * dphi_;
}

bool HumTracker::step() noexcept {
    if (state_ == HumState::Scanning) {
        if (!scan_done_) {
            scan_step();
            return true;
        }
        // Waiting for accept() or restart_acquisition(): the cycles that
        // arrive meanwhile are not analysed.
        q_head_ = q_len_ = stage_ = 0;
        return false;
    }
    if (q_len_ == 0) return false;
    const Cycle cy = queue_[q_head_];
    // The 8-point interpolation reads four samples past the cycle.
    if (write_ < cy.last + 5) return false;
    // A cycle that waited so long that the ring has gone round over it (a
    // caller that gave this tracker no jobs for a third of a second) is
    // dropped: read now, the interpolation would extrapolate tens of
    // thousands of samples outside its nodes and hand the acquisition a
    // cycle of about 1e30, which alone decides the scan's score. The read
    // goes back to cy.first - 4.
    if (write_ + 4 > cy.first + static_cast<std::uint64_t>(ring_mask_) + 1) {
        ++dropped_;
        finish_cycle();
        return true;
    }
    // One cycle's work is a fixed sequence of bounded jobs: per channel the
    // resampling in kResampleParts pieces and the transform, then the loop,
    // then the template, one channel at a time.
    const std::uint32_t ana = ch_ * kStepsPerChannel;
    if (stage_ < ana) {
        analyse(cy, stage_ / kStepsPerChannel, stage_ % kStepsPerChannel);
        ++stage_;
        return true;
    }
    last_c0_ = static_cast<std::int64_t>(cy.c0);
    if (state_ == HumState::Collecting) {
        collect();
        finish_cycle();
        return true;
    }
    if (stage_ == ana) {
        loop_step();
    } else {
        template_step(stage_ - ana - 1);
    }
    ++stage_;
    if (stage_ == ana + 1 + ch_) {
        ++count_;
        ++generation_;
        finish_cycle();
    }
    return true;
}

void HumTracker::finish_cycle() noexcept {
    stage_ = 0;
    q_head_ = (q_head_ + 1) % kQueue;
    if (q_len_ > 0) --q_len_;
}

// Resamples the cycle onto `grid_` points uniform in phase, by 8-point
// Lagrange interpolation at the exact (piecewise linear) phase of each
// sample, then transforms: X_n = (2 / N) sum x_m e^{-j 2 pi n m / N} is the
// complex amplitude c_n of x(phi) = sum Re(c_n e^{j n 2 pi phi}). `part` is
// 0 .. kResampleParts - 1 for a share of the grid, then the transform.
void HumTracker::analyse(const Cycle& cy, std::uint32_t c, std::uint32_t part) noexcept {
    static constexpr double kDen[kLagrangeTaps] = {
        // prod over i != j of (o_j - o_i), nodes o = -3 .. 4
        -5040.0, 720.0, -240.0, 144.0, -144.0, 240.0, -720.0, 5040.0};
    if (part == kResampleParts) {
        fft_.forward(grid_buf_.data(), spec_.data());
        const double s = 2.0 / static_cast<double>(grid_);
        for (std::uint32_t n = 1; n <= kHumMaxHarmonics; ++n) x_[c][n] = spec_[n] * s;
        return;
    }
    const float* xr = ring_x_[c].data();
    const std::uint32_t per = grid_ / kResampleParts;
    if (part == 0) rs_k_ = cy.first - 1;
    std::uint64_t k = rs_k_;
    for (std::uint32_t m = part * per; m < (part + 1) * per; ++m) {
        const double u = cy.c0 + static_cast<double>(m) / static_cast<double>(grid_);
        while (k < cy.last && ring_ph_[(k + 1) & ring_mask_] <= u) ++k;
        const double p0 = ring_ph_[k & ring_mask_];
        const double p1 = ring_ph_[(k + 1) & ring_mask_];
        const double d = (u - p0) / (p1 - p0);
        // Prefix and suffix products give each node's numerator without a
        // division per tap.
        double pre[kLagrangeTaps + 1], suf[kLagrangeTaps + 1];
        pre[0] = 1.0;
        for (std::uint32_t j = 0; j < kLagrangeTaps; ++j) pre[j + 1] = pre[j] * (d - (static_cast<double>(j) - 3.0));
        suf[kLagrangeTaps] = 1.0;
        for (std::uint32_t j = kLagrangeTaps; j-- > 0;) suf[j] = suf[j + 1] * (d - (static_cast<double>(j) - 3.0));
        double y = 0.0;
        for (std::uint32_t j = 0; j < kLagrangeTaps; ++j) {
            y += pre[j] * suf[j + 1] / kDen[j] * xr[(k + j - 3) & ring_mask_];
        }
        grid_buf_[m] = y;
    }
    rs_k_ = k;
}

// Least-squares phase of the cycle: each harmonic n up to n_lim votes
// arg(X_n C_n*) = n theta, weighted by the energy of its template that is
// coherent. A second pass cuts the weight of a vote that lies far from the
// first answer in units of its own phase noise (Cauchy weights), so a
// harmonic a guitar partial sits on does not drag the fit.
double HumTracker::phase_fit(double* r_cycles) const noexcept {
    double ang[kHumMaxChannels][kHumMaxHarmonics + 1];
    double w[kHumMaxChannels][kHumMaxHarmonics + 1];
    double num = 0.0, den = 0.0;
    for (std::uint32_t c = 0; c < ch_; ++c) {
        for (std::uint32_t n = 1; n <= nlim_; ++n) {
            const double cn2 = std::norm(tmpl_[c][n]);
            w[c][n] = 0.0;
            if (cn2 < 1e-24) continue;
            w[c][n] = cn2 * cn2 / (cn2 + spread(c, n));
            const std::complex<double> r = x_[c][n] * std::conj(tmpl_[c][n]);
            ang[c][n] = std::atan2(r.imag(), r.real());
            num += w[c][n] * n * ang[c][n];
            den += w[c][n] * n * n;
        }
    }
    if (den <= 1e-30) return 0.0;
    const double t0 = num / den;
    num = den = 0.0;
    double info = 0.0;
    for (std::uint32_t c = 0; c < ch_; ++c) {
        for (std::uint32_t n = 1; n <= nlim_; ++n) {
            if (w[c][n] == 0.0) continue;
            double e = ang[c][n] - n * t0;
            e -= kTwoPi * std::round(e / kTwoPi);
            const double s2 = (spread(c, n) + 1e-30) / (2.0 * std::norm(tmpl_[c][n]));
            const double wr = w[c][n] / (1.0 + e * e / (kCauchy * kCauchy * s2));
            num += wr * n * (n * t0 + e);
            den += wr * n * n;
            info += n * n / s2 / (1.0 + e * e / (kCauchy * kCauchy * s2));
        }
    }
    if (info > 1e-30) *r_cycles = std::max(kRFloor, kRInflate / (info * kTwoPi * kTwoPi));
    return den > 1e-30 ? num / den : t0;
}

// The cycle's phase against the template, whether the cycle is one to learn
// from at all, and the loop.
void HumTracker::loop_step() noexcept {
    double theta = 0.0, r_meas = 1e-6;
    disturbed_ = false;
    if (count_ >= 1) {
        theta = phase_fit(&r_meas);
        // A cycle that does not look like the template (a pick, a thump) is
        // not allowed to move the loop or the template: its scatter, in units
        // of the template's own, tells.
        if (count_ >= 8) {
            double dev = 0.0, cnt = 0.0;
            const std::complex<double> rot = std::polar(1.0, -theta);
            for (std::uint32_t c = 0; c < ch_; ++c) {
                std::complex<double> e = rot;
                for (std::uint32_t n = 1; n <= nlim_; ++n, e *= rot) {
                    const double t2 = std::norm(tmpl_[c][n]);
                    if (t2 < 1e-24) continue;
                    dev += std::norm(x_[c][n] * e - tmpl_[c][n]) / (spread(c, n) + 0.01 * t2 + 1e-30);
                    cnt += 1.0;
                }
            }
            disturbed_ = cnt > 0.0 && dev > kDisturbed * cnt;
            skipped_ = disturbed_ ? skipped_ + 1 : 0;
            if (skipped_ > kMaxSkipped) disturbed_ = false;
        }
    }
    coh_num_ = coh_den_ = 0.0;
    if (disturbed_) return;
    // Wild values (the first cycles, a burst) are cut at a phase where harmonic
    // n_lim is still within a quarter of a cycle.
    const double lim = std::min(0.02, 0.2 / static_cast<double>(nlim_));
    const double tc = std::clamp(theta / kTwoPi, -lim, lim);
    if (count_ >= 1) track(tc, r_meas);
    theta_used_ = tc * kTwoPi;
}

// A Kalman filter (constant-acceleration model, white jerk: Y. Bar-Shalom,
// X. R. Li, T. Kirubarajan, Estimation with Applications to Tracking and
// Navigation, Wiley 2001, section 6.2) on the phase error against the template,
// in cycles of the fundamental, with the clock in cycles of the fundamental.
// A drifting mains (constant acceleration of the phase error) is followed with
// no steady error, which a second-order loop cannot do, and the gain follows
// the measurement's own noise: R, from the harmonics' scatter, is tiny for a
// clean hum (the filter follows the measurement) and large under a loud guitar
// (it averages). Harmonic n sees n times the error, so what the filter leaves
// over matters n times as much: the phase the synthesiser reads is phase() +
// offset(), the filter's prediction of how far the hum is ahead of the
// accumulator.
void HumTracker::track(double tc, double r_meas) noexcept {
    const double stamp = static_cast<double>(last_c0_) + 0.5;
    if (!tracking_) {
        th_ = tc;
        v_ = a_ = 0.0;
        stamp_ = stamp;
        tracking_ = true;
        // The first measurement says nothing of velocity or acceleration.
        for (auto& row : p_) for (double& e : row) e = 0.0;
        p_[0][0] = r_meas;
        innov2_ = 0.0;
        p_[1][1] = 1e-6;
        p_[2][2] = 1e-9;
    } else {
        double dt = stamp - stamp_;
        if (dt < 0.5) dt = 0.5;
        advance(dt);
        // Measure: H = [1 0 0].
        const double innov = tc - th_;
        // The model's variance is a floor; what the innovations have shown
        // (bursts, a partial the fit could not tell from hum) raises it.
        innov2_ += 0.05 * (innov * innov - innov2_);
        const double r_use = std::max(r_meas, kRInnov * (innov2_ - p_[0][0]));
        const double sv = p_[0][0] + r_use;
        const double k0 = p_[0][0] / sv, k1 = p_[1][0] / sv, k2 = p_[2][0] / sv;
        th_ += k0 * innov;
        v_ += k1 * innov;
        a_ += k2 * innov;
        double np[3][3];
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                const double ki = i == 0 ? k0 : (i == 1 ? k1 : k2);
                np[i][j] = p_[i][j] - ki * p_[0][j];
            }
        }
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) p_[i][j] = np[i][j];
        stamp_ = stamp;
        a_ = std::clamp(a_, -kMaxAccel, kMaxAccel);
    }
    // Bring the state to the present, so the changes below leave the phase
    // the synthesiser reads continuous.
    advance(cum_ - stamp_);
    // The velocity is a frequency error: take it into f0 (so the accumulator
    // follows) and a share of the phase error into a small kick of the
    // accumulator, again against the offset, so the sum is unchanged.
    f_int_ = std::clamp(f_int_ * (1.0 + v_), nominal_ - kMaxOffsetHz, nominal_ + kMaxOffsetHz);
    v_ = 0.0;
    dphi_ = f_int_ / fs_;
    const double kick = std::clamp(kKick * th_, -0.3 * dphi_, 0.3 * dphi_);
    cum_ += kick;
    th_ -= kick;
    stamp_ = cum_;
    sig2_ += 0.1 * (tc * tc - sig2_);
    const double nl = 0.2 / std::sqrt(sig2_ + 1e-14);
    nlim_ = nl >= kHumMaxHarmonics ? kHumMaxHarmonics : (nl < 3.0 ? 3u : static_cast<std::uint32_t>(nl));
}

// x <- F x, P <- F P F' + Q over dt cycles.
void HumTracker::advance(double dt) noexcept {
    if (dt <= 0.0) return;
    th_ += v_ * dt + 0.5 * a_ * dt * dt;
    v_ += a_ * dt;
    const double f[3][3] = {{1.0, dt, 0.5 * dt * dt}, {0.0, 1.0, dt}, {0.0, 0.0, 1.0}};
    double fp[3][3], np[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) fp[i][j] = f[i][0] * p_[0][j] + f[i][1] * p_[1][j] + f[i][2] * p_[2][j];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) np[i][j] = fp[i][0] * f[j][0] + fp[i][1] * f[j][1] + fp[i][2] * f[j][2];
    const double d2 = dt * dt, d3 = d2 * dt, d4 = d3 * dt, d5 = d4 * dt;
    np[0][0] += kJerk * d5 / 20.0;
    np[0][1] += kJerk * d4 / 8.0;
    np[1][0] += kJerk * d4 / 8.0;
    np[0][2] += kJerk * d3 / 6.0;
    np[2][0] += kJerk * d3 / 6.0;
    np[1][1] += kJerk * d3 / 3.0;
    np[1][2] += kJerk * d2 / 2.0;
    np[2][1] += kJerk * d2 / 2.0;
    np[2][2] += kJerk * dt;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) p_[i][j] = np[i][j];
}

double HumTracker::offset(double phase) const noexcept {
    if (!tracking_) return 0.0;
    const double dt = phase - stamp_;
    return th_ + 0.5 * a_ * dt * dt;
}

void HumTracker::set_hold(bool hold) noexcept {
    if (hold && !hold_) begin_hold();
    hold_ = hold;
}

// What the held template starts from: its own spread, all of it present.
void HumTracker::begin_hold() noexcept {
    for (std::uint32_t c = 0; c < ch_; ++c) {
        for (std::uint32_t n = 1; n <= kHumMaxHarmonics; ++n) {
            noise_[c][n] = scatter_[c][n];
            present_[c][n] = 1.0;
        }
    }
}

// Held, the template no longer averages the music out, and the music pulls the
// loop: a phase error of a sixth of a cycle at a harmonic makes the
// subtraction add to it (audit 2026-12-27: harmonics 2 to 8 dB louder). So the
// share of the template still in the signal, in phase, is measured (the
// projection of each cycle on it, averaged over `adapt`), and no more than
// that share less its own standard error is subtracted: a hum that cannot be
// told from the programme is left alone, never added to. Runs on disturbed
// cycles too: a pick is exactly what the spread must learn.
void HumTracker::hold_step(std::uint32_t c, double alpha) noexcept {
    const std::complex<double> rot = std::polar(1.0, -theta_used_);
    std::complex<double> e = rot;
    const double error_share = 0.5 * alpha / (2.0 - alpha);
    for (std::uint32_t n = 1; n <= kHumMaxHarmonics; ++n, e *= rot) {
        const double cn2 = std::norm(tmpl_[c][n]);
        if (seen_[c][n] < 2 || cn2 < 1e-24) continue;
        const std::complex<double> xr = x_[c][n] * e;
        noise_[c][n] += kHoldNoiseAlpha * (std::norm(xr - tmpl_[c][n]) - noise_[c][n]);
        const double share = std::clamp((xr * std::conj(tmpl_[c][n])).real() / cn2, -kHoldMaxShare, kHoldMaxShare);
        present_[c][n] += alpha * (share - present_[c][n]);
        const double snr = cn2 * (2.0 - alpha) / (alpha * (scatter_[c][n] + 1e-30));
        const double sure = present_[c][n] - std::sqrt(error_share * noise_[c][n] / cn2);
        gain_[c][n] = smoothstep01((snr - kSnrLo) / (kSnrHi - kSnrLo)) * std::clamp(sure, 0.0, 1.0);
    }
}

// Folds the cycle (turned back by the phase error) into one channel's template
// and scatter, and works out the confidence of each harmonic.
void HumTracker::template_step(std::uint32_t c) noexcept {
    if (disturbed_) {
        if (hold_) hold_step(c, 1.0 - std::exp(-boost_ / (adapt_ * f_int_)));
        return;
    }
    const double boost = settle_ > 0 ? boost_ * kSettleBoost : boost_;
    const double alpha_c = 1.0 - std::exp(-boost / (adapt_ * f_int_));
    const std::complex<double> rot = std::polar(1.0, -theta_used_);
    std::complex<double> e = rot;
    for (std::uint32_t n = 1; n <= kHumMaxHarmonics; ++n, e *= rot) {
        // A harmonic never seen before (above the acquisition's 48) is a
        // plain running mean until its time constant is reached.
        const std::uint32_t m = seen_[c][n];
        const double alpha = std::max(alpha_c, 1.0 / static_cast<double>(m + 1));
        const bool learn = !hold_ || m < 2;
        const std::complex<double> xr = x_[c][n] * e;
        if (m == 0) {
            // The first cycle is all there is to go on: its scatter is taken
            // as its own energy, so nothing is trusted yet.
            tmpl_[c][n] = xr;
            scatter_[c][n] = std::norm(xr);
        } else if (learn) {
            // Huber's M-estimator (P. J. Huber, Robust Statistics, 1981): a
            // deviation beyond kHuber scatters counts as kHuber, so a pick's
            // broadband burst moves the template by a bounded step and the
            // scatter by a bounded amount.
            std::complex<double> d = xr - tmpl_[c][n];
            const double sigma2 = scatter_[c][n] + 0.01 * std::norm(tmpl_[c][n]) + 1e-30;
            const double lim2 = kHuber * kHuber * sigma2;
            double dd = std::norm(d);
            if (dd > lim2) {
                d *= std::sqrt(lim2 / dd);
                dd = lim2;
            }
            scatter_[c][n] += alpha * (dd - scatter_[c][n]);
            tmpl_[c][n] += alpha * d;
        }
        if (learn && m < 0xFFFFFFFFu) ++seen_[c][n];
        // Learned under a Hold that was on from the start: the hold begins here.
        if (learn && hold_) {
            noise_[c][n] = scatter_[c][n];
            present_[c][n] = 1.0;
        }
        const double cn2 = std::norm(tmpl_[c][n]);
        const double snr = cn2 * (2.0 - alpha) / (alpha * (scatter_[c][n] + 1e-30));
        gain_[c][n] = smoothstep01((snr - kSnrLo) / (kSnrHi - kSnrLo));
        if (n <= 48) {
            coh_num_ += cn2 * cn2 / (cn2 + scatter_[c][n] + 1e-30);
            coh_den_ += cn2 + scatter_[c][n];
        }
    }
    if (hold_) hold_step(c, alpha_c);
    if (c + 1 == ch_ && settle_ > 0) --settle_;
    if (c + 1 == ch_) coherence_ = coh_den_ > 1e-30 ? coh_num_ / coh_den_ : 0.0;
}

}  // namespace sonora::dsp

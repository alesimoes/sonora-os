// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tracker's acquisition (hum_tracker.h): collect cycle spectra, scan the
// frequency offset for the one at which harmonics line up, start the loop.
#include <algorithm>
#include <cmath>

#include "sonora/dsp/hum_tracker.h"

namespace sonora::dsp {

// After accept() the template is a coherent average over a second of a hum
// that may have moved, and the loop starts from its own estimate: for this
// many cycles the template is re-learned four times faster, which is what
// lets the loop settle whatever the job schedule (test_schedule_independence).
constexpr std::uint32_t kSettleCycles = 100;



namespace {
constexpr double kTwoPi = 6.283185307179586476925287;
constexpr double kAcqRange = 1.0, kAcqStep = 0.01;
constexpr std::uint32_t kAcqPerStep = 1;
static_assert(kHumAcqCandidates == 201, "-1..+1 Hz in 0.01 Hz steps");

// base^n by squaring: the rotation over a gap of n cycles.
std::complex<double> ipow(std::complex<double> base, std::uint32_t n) noexcept {
    std::complex<double> p(1.0, 0.0);
    for (; n != 0; n >>= 1) {
        if ((n & 1u) != 0) p *= base;
        base *= base;
    }
    return p;
}
}  // namespace

void HumTracker::collect() noexcept {
    for (std::uint32_t c = 0; c < ch_; ++c) {
        std::complex<double>* dst = &acq_[(static_cast<std::size_t>(acq_n_) * ch_ + c) * kHumAcqHarmonics];
        for (std::uint32_t n = 1; n <= kHumAcqHarmonics; ++n) dst[n - 1] = x_[c][n];
    }
    acq_stamp_[acq_n_] = static_cast<double>(last_c0_) + 0.5;
    ++count_;
    if (++acq_n_ < kHumAcqCycles) return;
    state_ = HumState::Scanning;
    scan_j_ = 0;
    scan_done_ = false;
}

// Mean over channels and harmonics 1..48 of the fraction of a harmonic's
// energy that adds up in phase over the window at the offset: 1 for a pure
// stationary hum, about 1 / kHumAcqCycles for anything else.
void HumTracker::scan_step() noexcept {
    // The window's cycles are not always consecutive: a cycle is dropped when
    // the jobs could not keep up (enqueue(), step()). Each cycle is turned by
    // its own distance from the one before, as accept() does from the stamps;
    // counting every cycle as the next one scored a hum off the nominal
    // frequency as noise whenever a cycle was missing.
    std::uint32_t gap[kHumAcqCycles];
    gap[0] = 0;
    for (std::uint32_t k = 1; k < kHumAcqCycles; ++k) {
        const double d = acq_stamp_[k] - acq_stamp_[k - 1];
        gap[k] = d < 1.5 ? 1u : static_cast<std::uint32_t>(std::min(d, 1048576.0) + 0.5);
    }
    for (std::uint32_t i = 0; i < kAcqPerStep && scan_j_ < kHumAcqCandidates; ++i, ++scan_j_) {
        const double delta = -kAcqRange + kAcqStep * scan_j_;
        const double dc = delta / nominal_;
        double acc = 0.0;
        for (std::uint32_t c = 0; c < ch_; ++c) {
            for (std::uint32_t n = 1; n <= kHumAcqHarmonics; ++n) {
                const std::complex<double> rot = std::polar(1.0, -kTwoPi * n * dc);
                std::complex<double> z(1.0, 0.0), sum(0.0, 0.0);
                double energy = 0.0;
                for (std::uint32_t k = 0; k < kHumAcqCycles; ++k) {
                    if (k != 0) z *= gap[k] == 1 ? rot : ipow(rot, gap[k]);
                    const std::complex<double> v = acq_[(static_cast<std::size_t>(k) * ch_ + c) * kHumAcqHarmonics + n - 1];
                    sum += v * z;
                    energy += std::norm(v);
                }
                if (energy > 1e-30) acc += std::norm(sum) / (kHumAcqCycles * energy);
            }
        }
        scan_score_[scan_j_] = acc / static_cast<double>(ch_ * kHumAcqHarmonics);
    }
    if (scan_j_ >= kHumAcqCandidates) finish_scan();
}

void HumTracker::finish_scan() noexcept {
    std::uint32_t best = 0;
    for (std::uint32_t j = 1; j < kHumAcqCandidates; ++j) {
        if (scan_score_[j] > scan_score_[best]) best = j;
    }
    double off = best;
    if (best > 0 && best + 1 < kHumAcqCandidates) {
        // Parabola through the peak and its neighbours: the step is coarser
        // than the lobe of the highest harmonic.
        const double a = scan_score_[best - 1], b = scan_score_[best], c = scan_score_[best + 1];
        const double den = a - 2.0 * b + c;
        if (den < 0.0) off += std::clamp(0.5 * (a - c) / den, -1.0, 1.0);
    }
    acq_delta_ = -kAcqRange + kAcqStep * off;
    acq_score_ = scan_score_[best];
    scan_done_ = true;
    if (auto_accept_ > 0.0) {
        if (acq_score_ >= auto_accept_) accept();
        else restart_acquisition();
    }
}

void HumTracker::restart_acquisition() noexcept {
    state_ = HumState::Collecting;
    acq_n_ = 0;
    scan_done_ = false;
    q_head_ = q_len_ = stage_ = 0;
}

// The template is the coherent average of the window's cycles, each turned by
// the offset's rotation up to the present: the accumulator ran at the nominal
// frequency through the scan, so the hum has moved on from the window's end
// by (offset / nominal) cycles per cycle of the fundamental. From here the
// accumulator runs at the found frequency and the template's phase holds.
void HumTracker::accept() noexcept {
    if (!acq_ready()) return;
    const double dc = acq_delta_ / nominal_;
    for (std::uint32_t c = 0; c < ch_; ++c) {
        for (std::uint32_t n = 1; n <= kHumAcqHarmonics; ++n) {
            std::complex<double> mean(0.0, 0.0);
            for (std::uint32_t k = 0; k < kHumAcqCycles; ++k) {
                const double ang = kTwoPi * n * dc * (acq_stamp_[k] - cum_);
                mean += acq_[(static_cast<std::size_t>(k) * ch_ + c) * kHumAcqHarmonics + n - 1] * std::polar(1.0, -ang);
            }
            mean /= static_cast<double>(kHumAcqCycles);
            double var = 0.0;
            for (std::uint32_t k = 0; k < kHumAcqCycles; ++k) {
                const double ang = kTwoPi * n * dc * (acq_stamp_[k] - cum_);
                var += std::norm(acq_[(static_cast<std::size_t>(k) * ch_ + c) * kHumAcqHarmonics + n - 1] * std::polar(1.0, -ang) - mean);
            }
            tmpl_[c][n] = mean;
            scatter_[c][n] = var / kHumAcqCycles;
            seen_[c][n] = kHumAcqCycles;
        }
    }
    if (hold_) begin_hold();
    f_int_ = std::clamp(nominal_ + acq_delta_, nominal_ - 1.0, nominal_ + 1.0);
    dphi_ = f_int_ / fs_;
    tracking_ = false;
    sig2_ = 1e-6;
    nlim_ = kHumAcqHarmonics;
    skipped_ = 0;
    settle_ = kSettleCycles;
    state_ = HumState::Tracking;
    scan_done_ = false;
    q_head_ = q_len_ = stage_ = 0;
}

}  // namespace sonora::dsp

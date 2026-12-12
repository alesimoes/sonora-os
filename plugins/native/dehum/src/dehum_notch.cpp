// SPDX-License-Identifier: GPL-3.0-or-later
#include "dehum_notch.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/hum_tracker.h"

namespace sonora::native::dehum {

namespace {
constexpr double kTwoPi = 6.283185307179586476925287;
// The poles move when f0 moves by this much: a hundredth of the narrowest
// width at the top harmonic, so the notches stay on their harmonics.
constexpr double kF0Step = 5e-4;
}  // namespace

bool NotchStage::prepare(double sample_rate, std::uint32_t channels) {
    fs_ = sample_rate;
    ch_ = channels;
    for (auto& v : re_) v.assign(dsp::kHumMaxHarmonics, 0.0);
    for (auto& v : im_) v.assign(dsp::kHumMaxHarmonics, 0.0);
    cr_.assign(dsp::kHumMaxHarmonics, 0.0);
    sr_.assign(dsp::kHumMaxHarmonics, 0.0);
    g2_.assign(dsp::kHumMaxHarmonics, 0.0);
    gt_.assign(dsp::kHumMaxHarmonics, 0.0);
    reset();
    return true;
}

void NotchStage::reset() noexcept {
    for (auto& v : re_) std::fill(v.begin(), v.end(), 0.0);
    for (auto& v : im_) std::fill(v.begin(), v.end(), 0.0);
    std::fill(g2_.begin(), g2_.end(), 0.0);
    std::fill(gt_.begin(), gt_.end(), 0.0);
    n_ = n_target_ = 0;
    f0_ = 0.0;
    comb_.clear();
    fresh_ = true;
}

// Poles p_n = r e^{j n w1} by repeated multiplication of the unit rotation (error under 1e-13 at
// n = 164), gains from the depth and the taper.
void NotchStage::design(double f0, const NotchSettings& s) noexcept {
    f0_ = f0;
    built_ = s;
    n_target_ = harmonics_under(f0, s.top_hz, fs_, kNotchMaxHarmonics);
    const double r = std::exp(-kTwoPi * 0.5 * s.width_hz / fs_);
    kin_ = 1.0 - r;
    // Unit rotations only: the pole radius is r for every harmonic (a
    // multiplied-up radius would be r^n and the upper notches far too wide).
    const std::complex<double> step = std::polar(1.0, kTwoPi * f0 / fs_);
    std::complex<double> u = step;
    full_ = 1.0 - std::pow(10.0, -s.depth_db / 20.0);
    comb_.clear();
    // Poles for every slot (a fading harmonic keeps a valid one), gains only
    // for the harmonics under Top.
    for (std::uint32_t n = 1; n <= dsp::kHumMaxHarmonics; ++n, u *= step) {
        cr_[n - 1] = r * u.real();
        sr_[n - 1] = r * u.imag();
        if (n > n_target_) {
            gt_[n - 1] = 0.0;
            continue;
        }
        const double share = depth_share(s.depth_db, s.taper_db_per_oct, n * f0);
        gt_[n - 1] = 2.0 * share;
        comb_.add(f0, n, full_ * share);
    }
    if (n_ < n_target_) n_ = n_target_;
}

// One step of the gain fade per call (a chunk of the plugin, 32 frames, so
// the fade is about 10 ms at 48 kHz); n_ shrinks once the top slots are 0.
void NotchStage::move_gains() noexcept {
    constexpr double kStep = 2.0 / 16.0;
    for (std::uint32_t h = 0; h < n_; ++h) {
        const double d = gt_[h] - g2_[h];
        g2_[h] += d > kStep ? kStep : (d < -kStep ? -kStep : d);
    }
    while (n_ > n_target_ && g2_[n_ - 1] == 0.0) --n_;
}

void NotchStage::render(const HumFinder& finder, const NotchSettings& s, const float* const* in, float* const* out,
                        std::uint32_t frames, double beta0, double beta1, bool listen) noexcept {
    const double f0 = finder.f0();
    // The depth itself reaches the bank through beta (smoothed per sample);
    // a redesign for it is needed only for the taper's shares.
    const bool depth_moved = s.taper_db_per_oct > 0.0 && s.depth_db != built_.depth_db;
    if (f0 > 1.0 && (std::fabs(f0 - f0_) > kF0Step || s.top_hz != built_.top_hz || depth_moved ||
                     s.taper_db_per_oct != built_.taper_db_per_oct || s.width_hz != built_.width_hz)) {
        design(f0, s);
    }
    if (f0 <= 1.0) {
        n_target_ = 0;
        std::fill(gt_.begin(), gt_.end(), 0.0);
    }
    if (fresh_ && n_target_ > 0) {
        // After a reset the resonators are at rest, so the first gains can
        // be the final ones with nothing to click: an instance reset at any
        // time then sounds like one that has run on silence since it was made
        // (the format drivers compare exactly that), not like one still
        // fading its bank in.
        for (std::uint32_t h = 0; h < dsp::kHumMaxHarmonics; ++h) g2_[h] = gt_[h];
        n_ = n_target_;
        fresh_ = false;
    }
    move_gains();
    const double db = frames > 0 ? (beta1 - beta0) / frames : 0.0;
    for (std::uint32_t c = 0; c < ch_; ++c) {
        double* zr = re_[c].data();
        double* zi = im_[c].data();
        const double* cr = cr_.data();
        const double* sr = sr_.data();
        const double* g2 = g2_.data();
        const std::uint32_t n = n_;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double x = in[c][i];
            const double k = kin_ * x;
            // Four partial sums: the sum has no dependence between harmonics,
            // so the loop is free to run in vector lanes.
            double a0 = 0.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
            std::uint32_t h = 0;
            for (; h + 4 <= n; h += 4) {
                const double r0 = cr[h] * zr[h] - sr[h] * zi[h] + k, i0 = sr[h] * zr[h] + cr[h] * zi[h];
                const double r1 = cr[h + 1] * zr[h + 1] - sr[h + 1] * zi[h + 1] + k,
                             i1 = sr[h + 1] * zr[h + 1] + cr[h + 1] * zi[h + 1];
                const double r2 = cr[h + 2] * zr[h + 2] - sr[h + 2] * zi[h + 2] + k,
                             i2 = sr[h + 2] * zr[h + 2] + cr[h + 2] * zi[h + 2];
                const double r3 = cr[h + 3] * zr[h + 3] - sr[h + 3] * zi[h + 3] + k,
                             i3 = sr[h + 3] * zr[h + 3] + cr[h + 3] * zi[h + 3];
                zr[h] = r0;
                zi[h] = i0;
                zr[h + 1] = r1;
                zi[h + 1] = i1;
                zr[h + 2] = r2;
                zi[h + 2] = i2;
                zr[h + 3] = r3;
                zi[h + 3] = i3;
                a0 += g2[h] * r0;
                a1 += g2[h + 1] * r1;
                a2 += g2[h + 2] * r2;
                a3 += g2[h + 3] * r3;
            }
            for (; h < n; ++h) {
                const double r0 = cr[h] * zr[h] - sr[h] * zi[h] + k, i0 = sr[h] * zr[h] + cr[h] * zi[h];
                zr[h] = r0;
                zi[h] = i0;
                a0 += g2[h] * r0;
            }
            const double removed = (beta0 + db * i) * ((a0 + a1) + (a2 + a3));
            out[c][i] = static_cast<float>(listen ? removed : x - removed);
        }
    }
}

}  // namespace sonora::native::dehum

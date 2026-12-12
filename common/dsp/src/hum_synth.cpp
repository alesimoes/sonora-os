// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/hum_synth.h"

#include <algorithm>
#include <cmath>

namespace sonora::dsp {

bool HumSynth::prepare() {
    if (!fft_.prepare(kHumTableSize / 2)) return false;
    for (auto& t : table_) t.assign(kHumTableSize, 0.0);
    half_.assign(kHumTableSize / 2, 0.0);
    spec_.assign(kHumTableSize / 4 + 1, {0.0, 0.0});
    pend_.assign(kHumTableSize / 2, {0.0, 0.0});
    reset();
    return true;
}

void HumSynth::reset() noexcept {
    cur_ = 0;
    nxt_ = 1;
    left_ = ramp_ = 0;
    stage_ = 0;
    active_ = false;
}

bool HumSynth::begin_rebuild(const std::complex<double>* a, std::uint32_t count, std::uint32_t ramp_samples) noexcept {
    if (left_ != 0 || stage_ != 0) return false;
    // The harmonics stay far below the half table's own Nyquist (the
    // series ends at 164; the half table's 1024 bins).
    const std::uint32_t top = kHumTableSize / 4 - 1;
    pend_n_ = count < top ? count : top;
    for (std::uint32_t k = 0; k < pend_n_; ++k) pend_[k] = a[k];
    pend_ramp_ = ramp_samples == 0 ? 1 : ramp_samples;
    stage_ = 1;
    return true;
}

bool HumSynth::build_step() noexcept {
    if (stage_ == 0) return false;
    // With X[k] = (M / 2) c_k (M the half table's 2048 points) the inverse,
    // which divides by M, returns sum_k Re(c_k e^{j 2 pi k u / M}). For the
    // odd points c_k is turned by e^{j pi k / M} (point 2u + 1 of the full
    // period).
    const double s = 0.5 * (kHumTableSize / 2);
    const bool odd = stage_ == 2;
    spec_[0] = {0.0, 0.0};
    for (std::uint32_t k = 1; k <= pend_n_; ++k) {
        std::complex<double> c = pend_[k - 1] * s;
        if (odd) c *= std::polar(1.0, 3.14159265358979323846 * k / (kHumTableSize / 2));
        spec_[k] = c;
    }
    for (std::uint32_t k = pend_n_ + 1; k <= kHumTableSize / 4; ++k) spec_[k] = {0.0, 0.0};
    fft_.inverse(spec_.data(), half_.data());
    const std::uint32_t free_slot = 3 - cur_ - nxt_;
    double* t = table_[free_slot].data();
    for (std::uint32_t u = 0; u < kHumTableSize / 2; ++u) t[2 * u + (odd ? 1 : 0)] = half_[u];
    if (!odd) {
        stage_ = 2;
        return true;
    }
    stage_ = 0;
    // The first table fades in from silence: the one it fades from is zeroed now,
    // not at reset(), which may run on the audio thread.
    if (!active_) std::fill(table_[cur_].begin(), table_[cur_].end(), 0.0);
    nxt_ = free_slot;
    ramp_ = pend_ramp_;
    left_ = ramp_;
    active_ = true;
    return false;
}

bool HumSynth::rebuild(const std::complex<double>* a, std::uint32_t count, std::uint32_t ramp_samples) noexcept {
    if (!begin_rebuild(a, count, ramp_samples)) return false;
    while (build_step()) {
    }
    return true;
}

double HumSynth::read(const double* t, double phase) noexcept {
    double p = phase - std::floor(phase);
    p *= kHumTableSize;
    const std::uint32_t i = static_cast<std::uint32_t>(p);
    const double f = p - i;
    constexpr std::uint32_t kMask = kHumTableSize - 1;
    const double y0 = t[(i + kHumTableSize - 1) & kMask], y1 = t[i & kMask];
    const double y2 = t[(i + 1) & kMask], y3 = t[(i + 2) & kMask];
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

double HumSynth::peek(double phase) const noexcept {
    if (!active_) return 0.0;
    const double a = read(table_[cur_].data(), phase);
    if (left_ == 0) return a;
    const double m = 1.0 - static_cast<double>(left_) / static_cast<double>(ramp_);
    return a + m * (read(table_[nxt_].data(), phase) - a);
}

double HumSynth::next(double phase) noexcept {
    const double y = peek(phase);
    if (left_ != 0 && --left_ == 0) {
        // The new table becomes the one being read; the old one is free.
        const std::uint32_t old = cur_;
        cur_ = nxt_;
        nxt_ = old;
    }
    return y;
}

}  // namespace sonora::dsp

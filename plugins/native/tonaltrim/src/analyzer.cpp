// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/analyzer.h"

#include <cmath>

namespace sonora::tonaltrim {

bool Analyzer::prepare(double rate, std::uint32_t n) {
    if (!bands_.build(rate, n) || !fft_.prepare(n)) return false;
    n_ = n;
    window_.assign(n, 0.0);
    double sw2 = 0.0;
    const double pi = 3.14159265358979323846;
    for (std::uint32_t i = 0; i < n; ++i) {
        // Periodic Hann: overlapped at any hop that divides n / 2 it sums
        // to a constant, and its ENBW is the 1.5 bins bands.h assumes.
        window_[i] = 0.5 - 0.5 * std::cos(2.0 * pi * i / n);
        sw2 += window_[i] * window_[i];
    }
    // sum (w x)^2 = (1/n) sum |X_k|^2; the one-sided bins count twice.
    scale_ = 2.0 / (n * sw2);
    windowed_.assign(n, 0.0);
    spectrum_.assign(n / 2 + 1, {});
    periodogram_.assign(n / 2 + 1, 0.0);
    return true;
}

void Analyzer::band_powers(const double* frame, double* power) noexcept SONORA_RT {
    for (std::uint32_t i = 0; i < n_; ++i) windowed_[i] = frame[i] * window_[i];
    fft_.forward(windowed_.data(), spectrum_.data());
    for (std::uint32_t k = 0; k <= n_ / 2; ++k) periodogram_[k] = std::norm(spectrum_[k]) * scale_;
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double* w = bands_.weights.data() + bands_.offset[b];
        const double* p = periodogram_.data() + bands_.first_bin[b];
        double acc = 0.0;
        for (std::uint32_t j = 0; j < bands_.bin_count[b]; ++j) acc += w[j] * p[j];
        power[b] = acc;
    }
}

}  // namespace sonora::tonaltrim

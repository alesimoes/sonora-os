// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_spectrum.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kMaxFft = 65536;

std::uint32_t padded_size(std::size_t len) {
    std::uint32_t n = 64;
    while (n < len && n < kMaxFft) n <<= 1;
    return std::min<std::uint32_t>(n * 2, kMaxFft);
}

}  // namespace

double Spectrum::at(double hz) const {
    const double x = hz / bin_hz;
    if (!(x >= 0.0) || x >= double(mag.size() - 1)) return 0.0;
    const std::size_t i = static_cast<std::size_t>(x);
    const double t = x - double(i);
    return mag[i] * (1.0 - t) + mag[i + 1] * t;
}

double Spectrum::mean(double lo_hz, double hi_hz) const {
    if (mag.empty()) return 0.0;
    const std::size_t a = std::min(mag.size() - 1, static_cast<std::size_t>(std::max(0.0, lo_hz / bin_hz)));
    const std::size_t b = std::min(mag.size(), static_cast<std::size_t>(std::max(0.0, hi_hz / bin_hz)));
    if (b <= a) return 0.0;
    double s = 0.0;
    for (std::size_t i = a; i < b; ++i) s += mag[i];
    return s / double(b - a);
}

dsp::RealFft& SpectrumMaker::fft(std::uint32_t n) {
    auto& slot = ffts_[n];
    if (!slot) {
        slot = std::make_unique<dsp::RealFft>();
        slot->prepare(n);
    }
    return *slot;
}

void SpectrumMaker::make(const Mono& m, std::size_t first, std::size_t last, Spectrum& out) {
    out.mag.clear();
    last = std::min(last, m.size());
    if (last <= first + 32) return;
    const std::size_t len = std::min<std::size_t>(last - first, kMaxFft / 2);
    const std::uint32_t n = padded_size(len);
    frame_.assign(n, 0.0);
    for (std::size_t i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(len));
        frame_[i] = w * m.samples[first + i];
    }
    bins_.assign(n / 2 + 1, {});
    fft(n).forward(frame_.data(), bins_.data());
    out.mag.resize(n / 2 + 1);
    for (std::size_t k = 0; k < out.mag.size(); ++k) out.mag[k] = std::sqrt(std::abs(bins_[k]));
    out.bin_hz = m.rate / double(n);
}

}  // namespace sonora::analyze::guitar_layer

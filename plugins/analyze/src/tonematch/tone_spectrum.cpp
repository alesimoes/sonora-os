// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>

#include "sonora/dsp/fft.h"
#include "tone_audio.h"
#include "tone_spectral.h"

namespace sonora::analyze::tonematch {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kGateRel = 1e-5;  // 50 dB under the loudest frame (power)
constexpr double kFloorRel = 1e-8; // 80 dB under the loudest band (power)
}  // namespace

LongTermSpectrum long_term_spectrum(const std::vector<float>& x, double rate) {
    LongTermSpectrum out;
    const std::uint32_t n = kLongTermFft;
    out.bin_hz = rate / double(n);
    out.power.assign(n / 2 + 1, 0.0);
    if (x.empty()) return out;
    sonora::dsp::RealFft fft;
    if (!fft.prepare(n)) return out;
    std::vector<double> win(n), buf(n);
    std::vector<std::complex<double>> spec(n / 2 + 1);
    double wsum2 = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(n));
        wsum2 += win[i] * win[i];
    }
    struct Frame {
        std::size_t start;
        double ms;
    };
    std::vector<Frame> frames;
    const std::size_t hop = n / 2;
    for (std::size_t s = 0; s + n <= x.size(); s += hop) frames.push_back({s, mean_square(x, s, s + n)});
    if (frames.empty()) frames.push_back({0, mean_square(x, 0, x.size())});  // shorter than one frame: zero-padded
    double max_ms = 0.0;
    for (const auto& f : frames) max_ms = std::max(max_ms, f.ms);
    if (!(max_ms > 0.0)) return out;
    int used = 0;
    for (const auto& f : frames) {
        if (f.ms < max_ms * kGateRel) continue;
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::size_t k = f.start + i;
            buf[i] = k < x.size() ? double(x[k]) * win[i] : 0.0;
        }
        fft.forward(buf.data(), spec.data());
        for (std::uint32_t k = 0; k <= n / 2; ++k) out.power[k] += std::norm(spec[k]) / wsum2;
        ++used;
    }
    for (double& p : out.power) p /= double(used);
    out.valid = used > 0;
    return out;
}

void fill_fine_spectrum(const LongTermSpectrum& s, FeatureValue& fine_db) {
    fine_db.valid = false;
    if (!s.valid) return;
    std::vector<double> band(kFineBands, 0.0);
    double peak = 0.0;
    for (int k = 0; k < kFineBands; ++k) {
        const double lo = kFineLowHz * std::pow(2.0, double(k) / 12.0);
        const double hi = kFineLowHz * std::pow(2.0, double(k + 1) / 12.0);
        std::size_t b0 = static_cast<std::size_t>(std::ceil(lo / s.bin_hz));
        std::size_t b1 = static_cast<std::size_t>(std::ceil(hi / s.bin_hz));
        if (b1 <= b0) {
            b0 = static_cast<std::size_t>(std::lround(0.5 * (lo + hi) / s.bin_hz));
            b1 = b0 + 1;
        }
        b1 = std::min(b1, s.power.size());
        if (b0 >= b1) return;  // band above Nyquist
        double acc = 0.0;
        for (std::size_t b = b0; b < b1; ++b) acc += s.power[b];
        band[std::size_t(k)] = acc / double(b1 - b0);
        peak = std::max(peak, band[std::size_t(k)]);
    }
    if (!(peak > 0.0)) return;
    for (int k = 0; k < kFineBands; ++k) fine_db.values[std::size_t(k)] = power_db(band[std::size_t(k)] + peak * kFloorRel);
    fine_db.valid = true;
}

void fill_fizz(const LongTermSpectrum& s, FeatureValue& flatness, FeatureValue& level_db) {
    flatness.valid = level_db.valid = false;
    if (!s.valid) return;
    const std::size_t lo = static_cast<std::size_t>(std::ceil(5000.0 / s.bin_hz));
    const std::size_t hi = std::min(static_cast<std::size_t>(12000.0 / s.bin_hz), s.power.size());
    const std::size_t all0 = static_cast<std::size_t>(std::ceil(20.0 / s.bin_hz));
    if (hi <= lo + 8) return;
    double hf = 0.0, total = 0.0;
    for (std::size_t b = all0; b < s.power.size(); ++b) total += s.power[b];
    for (std::size_t b = lo; b < hi; ++b) hf += s.power[b];
    if (!(total > 0.0) || !(hf > 0.0)) return;
    const double mean = hf / double(hi - lo);
    double log_sum = 0.0;
    for (std::size_t b = lo; b < hi; ++b) log_sum += std::log(s.power[b] + mean * 1e-10);
    flatness.values[0] = std::exp(log_sum / double(hi - lo)) / mean;
    level_db.values[0] = power_db(hf / total);
    flatness.valid = level_db.valid = true;
}

}  // namespace sonora::analyze::tonematch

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
constexpr std::uint32_t kFrame = 2048, kHop = 1024;
constexpr int kMel = 40;
constexpr double kLowHz = 80.0, kHighHz = 10000.0;
constexpr double kGateRel = 1e-4;  // 40 dB under the loudest frame
constexpr std::size_t kMinFrames = 8;

double hz_to_mel(double f) { return 2595.0 * std::log10(1.0 + f / 700.0); }
double mel_to_hz(double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); }

// Triangular filter weights per FFT bin.
std::vector<std::vector<double>> mel_bank(double rate) {
    const double bin_hz = rate / double(kFrame);
    const std::size_t bins = kFrame / 2 + 1;
    std::vector<double> edge(kMel + 2);
    const double m0 = hz_to_mel(kLowHz), m1 = hz_to_mel(kHighHz);
    for (int i = 0; i < kMel + 2; ++i) edge[std::size_t(i)] = mel_to_hz(m0 + (m1 - m0) * double(i) / double(kMel + 1));
    std::vector<std::vector<double>> bank(kMel, std::vector<double>(bins, 0.0));
    for (int i = 0; i < kMel; ++i)
        for (std::size_t b = 0; b < bins; ++b) {
            const double f = double(b) * bin_hz;
            const double l = edge[std::size_t(i)], c = edge[std::size_t(i) + 1], r = edge[std::size_t(i) + 2];
            if (f > l && f < c) bank[std::size_t(i)][b] = (f - l) / (c - l);
            else if (f >= c && f < r) bank[std::size_t(i)][b] = (r - f) / (r - c);
        }
    return bank;
}

}  // namespace

void fill_mfcc(const std::vector<float>& x, double rate, FeatureValue& mfcc) {
    mfcc.valid = false;
    if (x.size() < kFrame) return;
    std::vector<std::size_t> starts;
    std::vector<double> ms;
    double max_ms = 0.0;
    for (std::size_t s = 0; s + kFrame <= x.size(); s += kHop) {
        starts.push_back(s);
        ms.push_back(mean_square(x, s, s + kFrame));
        max_ms = std::max(max_ms, ms.back());
    }
    if (!(max_ms > 0.0)) return;
    sonora::dsp::RealFft fft;
    if (!fft.prepare(kFrame)) return;
    const auto bank = mel_bank(rate);
    std::vector<double> win(kFrame), buf(kFrame);
    std::vector<std::complex<double>> spec(kFrame / 2 + 1);
    double wsum2 = 0.0;
    for (std::uint32_t i = 0; i < kFrame; ++i) {
        win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kFrame));
        wsum2 += win[i] * win[i];
    }
    // DCT-II basis, coefficients 1..13.
    std::vector<std::vector<double>> dct(kMfccCoeffs, std::vector<double>(kMel));
    for (int j = 0; j < kMfccCoeffs; ++j)
        for (int i = 0; i < kMel; ++i)
            dct[std::size_t(j)][std::size_t(i)] = std::sqrt(2.0 / kMel) * std::cos(kPi * double(j + 1) * (double(i) + 0.5) / kMel);
    std::vector<std::vector<double>> coeffs;
    for (std::size_t f = 0; f < starts.size(); ++f) {
        if (ms[f] < max_ms * kGateRel) continue;
        for (std::uint32_t i = 0; i < kFrame; ++i) buf[i] = double(x[starts[f] + i]) * win[i];
        fft.forward(buf.data(), spec.data());
        std::vector<double> logm(kMel);
        for (int m = 0; m < kMel; ++m) {
            double e = 0.0;
            for (std::size_t b = 0; b < spec.size(); ++b) e += bank[std::size_t(m)][b] * std::norm(spec[b]) / wsum2;
            logm[std::size_t(m)] = power_db(e + 1e-12);
        }
        std::vector<double> c(kMfccCoeffs, 0.0);
        for (int j = 0; j < kMfccCoeffs; ++j)
            for (int i = 0; i < kMel; ++i) c[std::size_t(j)] += dct[std::size_t(j)][std::size_t(i)] * logm[std::size_t(i)];
        coeffs.push_back(std::move(c));
    }
    if (coeffs.size() < kMinFrames) return;
    for (int j = 0; j < kMfccCoeffs; ++j) {
        double mean = 0.0;
        for (const auto& c : coeffs) mean += c[std::size_t(j)];
        mean /= double(coeffs.size());
        double var = 0.0;
        for (const auto& c : coeffs) var += (c[std::size_t(j)] - mean) * (c[std::size_t(j)] - mean);
        mfcc.values[std::size_t(j)] = mean;
        mfcc.values[std::size_t(kMfccCoeffs + j)] = std::sqrt(var / double(coeffs.size()));
    }
    mfcc.valid = true;
}

}  // namespace sonora::analyze::tonematch

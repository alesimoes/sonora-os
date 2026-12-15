// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/spectral_match/filter_design.h"

#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::spectral_match {
namespace {

using Cx = std::complex<double>;
constexpr double kLn10Over20 = 0.11512925464970229;

}  // namespace

const char* phase_name(Phase p) { return p == Phase::Linear ? "linear" : "minimum"; }

bool parse_phase(const std::string& s, Phase& out) {
    if (s == "minimum") out = Phase::Minimum;
    else if (s == "linear") out = Phase::Linear;
    else return false;
    return true;
}

bool design_filter(const GainCurve& g, Phase phase, std::vector<float>& ir, std::string& error) {
    if (!g.valid()) {
        error = "spectral match: the gain curve is not valid (size, finite values, -24..+12 dB)";
        return false;
    }
    dsp::RealFft fft;
    if (!fft.prepare(kFftSize)) {
        error = "spectral match: could not set up the FFT";
        return false;
    }
    std::vector<Cx> spec(kBins);
    std::vector<double> t(kFftSize);
    if (phase == Phase::Linear) {
        for (std::size_t k = 0; k < kBins; ++k) spec[k] = Cx(std::pow(10.0, double(g.gain_db[k]) / 20.0), 0.0);
        fft.inverse(spec.data(), t.data());  // zero phase: symmetric around 0
        ir.resize(kFftSize);
        for (std::uint32_t n = 0; n < kFftSize; ++n) ir[n] = static_cast<float>(t[(n + kFftSize / 2) % kFftSize]);
        return true;
    }
    // Minimum phase by the folded real cepstrum.
    for (std::size_t k = 0; k < kBins; ++k) spec[k] = Cx(double(g.gain_db[k]) * kLn10Over20, 0.0);
    fft.inverse(spec.data(), t.data());  // real cepstrum of ln|H|
    std::vector<double> folded(kFftSize, 0.0);
    folded[0] = t[0];
    for (std::uint32_t n = 1; n < kFftSize / 2; ++n) folded[n] = 2.0 * t[n];
    folded[kFftSize / 2] = t[kFftSize / 2];
    fft.forward(folded.data(), spec.data());
    for (std::size_t k = 0; k < kBins; ++k) spec[k] = std::exp(spec[k]);
    spec[0] = Cx(spec[0].real(), 0.0);
    spec[kBins - 1] = Cx(spec[kBins - 1].real(), 0.0);
    fft.inverse(spec.data(), t.data());
    ir.resize(kFftSize);
    for (std::uint32_t n = 0; n < kFftSize; ++n) ir[n] = static_cast<float>(t[n]);
    return true;
}

std::vector<double> response_db(const std::vector<float>& ir) {
    dsp::RealFft fft;
    std::vector<double> x(kFftSize, 0.0);
    for (std::size_t i = 0; i < ir.size() && i < kFftSize; ++i) x[i] = ir[i];
    std::vector<Cx> X(kBins);
    std::vector<double> out(kBins);
    if (!fft.prepare(kFftSize)) return out;
    fft.forward(x.data(), X.data());
    for (std::size_t k = 0; k < kBins; ++k) out[k] = 20.0 * std::log10(std::max(std::abs(X[k]), 1e-12));
    return out;
}

bool apply_filter(const std::vector<float>& x, const std::vector<float>& ir, Phase phase, std::vector<float>& out,
                  std::string& error) {
    if (x.empty() || ir.empty()) {
        error = "spectral match: nothing to filter";
        return false;
    }
    std::uint32_t m = 4;
    while (m < x.size() + ir.size() - 1) m <<= 1;
    dsp::RealFft fft;
    if (!fft.prepare(m)) {
        error = "spectral match: could not set up the FFT";
        return false;
    }
    std::vector<double> a(m, 0.0), b(m, 0.0);
    for (std::size_t i = 0; i < x.size(); ++i) a[i] = x[i];
    for (std::size_t i = 0; i < ir.size(); ++i) b[i] = ir[i];
    std::vector<Cx> A(m / 2 + 1), B(m / 2 + 1);
    fft.forward(a.data(), A.data());
    fft.forward(b.data(), B.data());
    for (std::size_t k = 0; k < A.size(); ++k) A[k] *= B[k];
    fft.inverse(A.data(), a.data());
    const std::size_t latency = phase == Phase::Linear ? kFftSize / 2 : 0;
    out.resize(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) out[i] = static_cast<float>(a[i + latency]);
    return true;
}

}  // namespace sonora::spectral_match

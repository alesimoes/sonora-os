// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/spectral_match/gain_curve.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::spectral_match {

bool GainCurve::valid() const {
    if (gain_db.size() != kBins || !(sample_rate >= 8000.0)) return false;
    for (float v : gain_db)
        if (!std::isfinite(v) || v < kMinGainDb || v > kMaxGainDb) return false;
    return true;
}

GainCurve flat_curve(double sample_rate) {
    GainCurve g;
    g.sample_rate = sample_rate;
    g.gain_db.assign(kBins, 0.0f);
    return g;
}

bool power_spectrum(const std::vector<float>& x, std::vector<double>& power) {
    if (x.size() < kFftSize) return false;
    constexpr double kPi = 3.14159265358979323846;
    dsp::RealFft fft;
    if (!fft.prepare(kFftSize)) return false;
    std::vector<double> win(kFftSize);
    double wsq = 0.0;
    for (std::uint32_t i = 0; i < kFftSize; ++i) {
        win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kFftSize));
        wsq += win[i] * win[i];
    }
    const double c = 1.0 / (double(kFftSize) * wsq);
    power.assign(kBins, 0.0);
    std::vector<double> frame(kFftSize);
    std::vector<std::complex<double>> X(kBins);
    std::size_t frames = 0;
    for (std::size_t pos = 0; pos + kFftSize <= x.size(); pos += kFftSize / 2, ++frames) {
        for (std::uint32_t i = 0; i < kFftSize; ++i) frame[i] = win[i] * double(x[pos + i]);
        fft.forward(frame.data(), X.data());
        for (std::size_t k = 0; k < kBins; ++k) power[k] += std::norm(X[k]) * c * ((k == 0 || k == kBins - 1) ? 1.0 : 2.0);
    }
    for (double& p : power) p /= double(frames);
    return true;
}

std::vector<double> smoothed_db(const std::vector<double>& power, double sample_rate, double octave_fraction) {
    std::vector<double> cum(power.size() + 1, 0.0);
    for (std::size_t k = 0; k < power.size(); ++k) cum[k + 1] = cum[k] + power[k];
    const double bin_hz = sample_rate / double(kFftSize);
    const double grow = std::pow(2.0, octave_fraction / 2.0) - 1.0;
    std::vector<double> out(power.size());
    for (std::size_t k = 0; k < power.size(); ++k) {
        // Never narrower than nine lines (3.3 Hz): one line's periodogram is noise, and
        // a filter cannot follow noise from one pass to the next.
        const std::size_t h = std::max<std::size_t>(4, static_cast<std::size_t>(std::llround(double(k) * grow)));
        const std::size_t a = k > h ? k - h : 0, b = std::min(power.size(), k + h + 1);
        const double mean = (cum[b] - cum[a]) / double(b - a);
        out[k] = 10.0 * std::log10(std::max(mean, 1e-20));
    }
    (void)bin_hz;
    return out;
}

std::size_t clamp_curve(GainCurve& g) {
    std::size_t n = 0;
    for (float& v : g.gain_db) {
        const float c = std::min(float(kMaxGainDb), std::max(float(kMinGainDb), v));
        if (c != v) ++n;
        v = c;
    }
    return n;
}

}  // namespace sonora::spectral_match

// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_flux.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "drum_dsp.h"
#include "sonora/dsp/fft.h"

namespace sonora::analyze::drum {
namespace {

constexpr std::size_t kFft = 1024;  // 21 ms: resolves 45 Hz from 55 Hz well enough, hits are 10s of ms
constexpr std::size_t kHop = 96;    // 2 ms
constexpr std::size_t kLag = 4;     // frames: the past a bin is compared with (8 ms)
constexpr std::size_t kBins = 341;  // up to 16 kHz
constexpr std::size_t kPeakSpan = 10;  // frames each side: one onset per 40 ms at most

// Log magnitude of every bin of every frame. A Hann window, so the amplitude
// of a sine is |X| * 4 / N; the 2000 makes a 1e-3 amplitude the knee, below
// which a bin's random fluctuation (the log of a Rayleigh variable) is not
// counted as a rise.
std::vector<float> log_spectra(const std::vector<float>& x, std::size_t frames) {
    sonora::dsp::Fft fft;
    fft.prepare(static_cast<std::uint32_t>(kFft));
    std::vector<double> win(kFft);
    for (std::size_t i = 0; i < kFft; ++i) win[i] = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * double(i) / double(kFft));
    std::vector<std::complex<double>> buf(kFft);
    std::vector<float> out(frames * kBins);
    for (std::size_t t = 0; t < frames; ++t) {
        for (std::size_t i = 0; i < kFft; ++i) buf[i] = double(x[t * kHop + i]) * win[i];
        fft.forward(buf.data());
        for (std::size_t k = 0; k < kBins; ++k)
            out[t * kBins + k] = static_cast<float>(std::log1p(2000.0 * std::abs(buf[k]) * 4.0 / double(kFft)));
    }
    return out;
}

double quantile(std::vector<double> v, double q) {
    const std::size_t i = static_cast<std::size_t>(q * double(v.size() - 1));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(i), v.end());
    return v[i];
}

}  // namespace

std::vector<std::size_t> flux_onsets(const std::vector<float>& x) {
    std::vector<std::size_t> out;
    if (x.size() < kFft + kHop * (kLag + 2)) return out;
    const std::size_t frames = (x.size() - kFft) / kHop + 1;
    const std::vector<float> lm = log_spectra(x, frames);

    std::vector<double> flux(frames, 0.0);
    for (std::size_t t = kLag; t < frames; ++t) {
        double f = 0.0;
        for (std::size_t k = 2; k < kBins; ++k) f += std::max(0.0f, lm[t * kBins + k] - lm[(t - kLag) * kBins + k]);
        flux[t] = f;
    }
    const double med = quantile(flux, 0.5), top = quantile(flux, 0.99);
    // A fifth of the way from the typical frame to the strong ones: a soft hit
    // (velocity 0.5 against 0.8) is still well over it in a log spectrum.
    const double thr = med + 0.2 * (top - med);
    if (!(top > med)) return out;
    for (std::size_t t = kLag; t < frames; ++t) {
        if (flux[t] < thr) continue;
        const std::size_t a = t > kPeakSpan ? t - kPeakSpan : 0, b = std::min(frames, t + kPeakSpan + 1);
        bool peak = true;
        for (std::size_t u = a; u < b && peak; ++u) peak = flux[u] < flux[t] || (flux[u] == flux[t] && u >= t);
        // The rise is under way when the window has the hit in its first
        // quarter, so the onset is near the start of the frame.
        if (peak) out.push_back(t * kHop + kFft / 4);
    }
    return out;
}

}  // namespace sonora::analyze::drum

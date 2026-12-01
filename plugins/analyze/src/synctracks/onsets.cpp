// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/onsets.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLogGain = 1000.0;
constexpr double kMeanSeconds = 0.15;  // each side of the local mean
constexpr double kPeakSeconds = 0.03;  // a peak is the largest within this
constexpr float kPeakFloor = 0.2f;
// Below this full-scale RMS over a window the input counts as silent, so
// noise at -90 dBFS never becomes onsets.
constexpr double kSilentRms = 3e-5;

void flux(const std::vector<float>& x, const std::atomic<bool>* cancel, bool& stopped, std::vector<float>& f) {
    stopped = false;
    f.clear();
    if (x.size() < std::size_t(kOnsetWindow)) return;
    dsp::RealFft fft;
    if (!fft.prepare(kOnsetWindow)) return;
    constexpr int kBins = kOnsetWindow / 2;
    std::vector<double> win(kOnsetWindow), frame(kOnsetWindow), prev(kBins, 0.0), cur(kBins, 0.0);
    double wsum = 0.0;
    for (int i = 0; i < kOnsetWindow; ++i) wsum += win[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / kOnsetWindow);
    std::vector<std::complex<double>> spec(kBins + 1);
    const std::size_t n = (x.size() - kOnsetWindow) / kOnsetHop + 1;
    f.assign(n, 0.0f);
    for (std::size_t t = 0; t < n; ++t) {
        if ((t & 1023u) == 0 && cancel && cancel->load()) {
            stopped = true;
            return;
        }
        const float* p = &x[t * kOnsetHop];
        double e = 0.0;
        for (int i = 0; i < kOnsetWindow; ++i) {
            frame[std::size_t(i)] = p[i] * win[std::size_t(i)];
            e += double(p[i]) * p[i];
        }
        const bool silent = std::sqrt(e / kOnsetWindow) < kSilentRms;
        fft.forward(frame.data(), spec.data());
        double s = 0.0;
        for (int k = 0; k < kBins; ++k) {
            cur[std::size_t(k)] = silent ? 0.0 : std::log1p(kLogGain * std::abs(spec[std::size_t(k) + 1]) / wsum);
            if (t > 0) s += std::max(0.0, cur[std::size_t(k)] - prev[std::size_t(k)]);
        }
        f[t] = static_cast<float>(s / kBins);
        std::swap(prev, cur);
    }
}

// The flux less its local mean, rectified, over the mean of its top 5 %.
bool normalise(const std::vector<float>& f, double frame_rate, std::vector<float>& o) {
    const std::size_t n = f.size();
    o.assign(n, 0.0f);
    if (n < 3) return false;
    const std::size_t half = std::max<std::size_t>(2, std::size_t(kMeanSeconds * frame_rate));
    std::vector<double> cum(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) cum[i + 1] = cum[i] + f[i];
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t a = i > half ? i - half : 0, b = std::min(n, i + half + 1);
        o[i] = static_cast<float>(std::max(0.0, f[i] - (cum[b] - cum[a]) / double(b - a)));
    }
    std::vector<float> sorted(o);
    const std::size_t top = std::max<std::size_t>(1, n / 20);
    std::nth_element(sorted.begin(), sorted.end() - std::ptrdiff_t(top), sorted.end());
    double floor_scale = 0.0;
    for (std::size_t i = n - top; i < n; ++i) floor_scale += sorted[i];
    floor_scale /= double(top);
    // A sparse part (one note a beat) has fewer onset frames than the top
    // 5 %, which then measures its noise; 30 % of the loudest onset within
    // 2 s keeps that noise below the peak floor. Blocks of 1 s keep it linear.
    const std::size_t block = std::max<std::size_t>(1, std::size_t(frame_rate));
    const std::size_t blocks = (n + block - 1) / block;
    std::vector<float> bmax(blocks, 0.0f);
    for (std::size_t i = 0; i < n; ++i) bmax[i / block] = std::max(bmax[i / block], o[i]);
    std::vector<float> scale(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t b = i / block;
        float m = 0.0f;
        for (std::size_t k = b > 2 ? b - 2 : 0; k <= std::min(blocks - 1, b + 2); ++k) m = std::max(m, bmax[k]);
        scale[i] = static_cast<float>(std::max(floor_scale, 0.3 * m));
    }
    if (!(floor_scale > 1e-6)) return false;
    for (std::size_t i = 0; i < n; ++i) o[i] = static_cast<float>(std::min(4.0, double(o[i]) / double(scale[i])));
    return true;
}

}  // namespace

bool detect_onsets(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out) {
    out.clear();
    std::vector<float> f, o;
    bool stopped = false;
    flux(x, cancel, stopped, f);
    if (stopped) return false;
    const double frame_rate = rate / kOnsetHop;
    if (!normalise(f, frame_rate, o)) return true;
    const int n = int(o.size());
    const int half = std::max(2, int(kPeakSeconds * frame_rate));
    // The noise gate: a peak must stand 8 MADs above the function's median,
    // so the steady flicker of a noisy sustained part (one local maximum per
    // peak window) is never an onset. Percussive material has a median and
    // MAD near 0 and is not touched.
    std::vector<float> tmp(o);
    std::nth_element(tmp.begin(), tmp.begin() + std::ptrdiff_t(tmp.size() / 2), tmp.end());
    const float med = tmp[tmp.size() / 2];
    for (float& v : tmp) v = std::fabs(v - med);
    std::nth_element(tmp.begin(), tmp.begin() + std::ptrdiff_t(tmp.size() / 2), tmp.end());
    const float gate = std::max(kPeakFloor, med + 8.0f * tmp[tmp.size() / 2]);
    for (int t = 1; t + 1 < n; ++t) {
        const float v = o[std::size_t(t)];
        if (v < gate) continue;
        bool top = true;
        for (int d = 1; d <= half && top; ++d) {
            if (t - d >= 0 && o[std::size_t(t - d)] >= v) top = false;
            if (t + d < n && o[std::size_t(t + d)] > v) top = false;
        }
        if (!top) continue;
        // The parabola through the peak and its neighbours, from the raw
        // flux so the local mean does not bend it.
        const double a = f[std::size_t(t - 1)], b = f[std::size_t(t)], c = f[std::size_t(t + 1)];
        const double den = a - 2.0 * b + c;
        const double shift = den < 0.0 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        out.push_back({(t + shift) * kOnsetHop, std::min(1.0f, v)});
    }
    return true;
}

}  // namespace sonora::analyze::synctracks

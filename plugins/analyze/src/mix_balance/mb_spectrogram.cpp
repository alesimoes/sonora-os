// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_spectrogram.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::mixbalance {
namespace {
constexpr double kPi = 3.14159265358979323846;
}

int erb_band_of(double hz) {
    if (!(hz > 0.0)) return -1;
    const double e = 21.4 * std::log10(1.0 + 0.00437 * hz);  // Glasberg & Moore (1990)
    const int b = static_cast<int>(std::floor(e)) - 1;
    return b >= 0 && b < kMaskingBands ? b : -1;
}

int mix_band_of(double hz) {
    for (std::size_t b = 0; b < kMixBands; ++b)
        if (hz >= kMixBandEdgesHz[b] && hz < kMixBandEdgesHz[b + 1]) return static_cast<int>(b);
    return -1;
}

double erb_band_centre_hz(int b) { return std::sqrt(masking_band_low_hz(b) * masking_band_high_hz(b)); }

bool compute_spectrogram(const std::vector<float>& x, double rate, Spectrogram& out) {
    out = Spectrogram{};
    out.rate = rate;
    if (x.empty() || !(rate >= 32000.0)) return false;
    dsp::RealFft fft;
    if (!fft.prepare(kFft)) return false;

    std::vector<int> erb_of(kFft / 2 + 1, -1), band_of(kFft / 2 + 1, -1);
    for (std::uint32_t k = 1; k <= kFft / 2; ++k) {
        const double hz = double(k) * rate / double(kFft);
        erb_of[k] = erb_band_of(hz);
        band_of[k] = mix_band_of(hz);
    }
    std::vector<double> win(kFft), buf(kFft);
    std::vector<std::complex<double>> spec(kFft / 2 + 1);
    double wsum2 = 0.0;
    for (std::uint32_t i = 0; i < kFft; ++i) {
        win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kFft));
        wsum2 += win[i] * win[i];
    }
    // A signal shorter than one frame is one zero-padded frame.
    const std::size_t frames = x.size() < kFft ? 1 : (x.size() - kFft) / kHop + 1;
    out.frames = frames;
    out.erb.assign(frames * kMaskingBands, 0.0f);
    out.band8.assign(frames * kMixBands, 0.0f);
    out.total.assign(frames, 0.0f);
    std::vector<double> erb_acc(kMaskingBands), band_acc(kMixBands);
    for (std::size_t t = 0; t < frames; ++t) {
        const std::size_t start = t * kHop;
        for (std::uint32_t i = 0; i < kFft; ++i) {
            const std::size_t k = start + i;
            buf[i] = k < x.size() ? double(x[k]) * win[i] : 0.0;
        }
        fft.forward(buf.data(), spec.data());
        std::fill(erb_acc.begin(), erb_acc.end(), 0.0);
        std::fill(band_acc.begin(), band_acc.end(), 0.0);
        for (std::uint32_t k = 1; k <= kFft / 2; ++k) {
            if (erb_of[k] < 0 && band_of[k] < 0) continue;
            const double p = std::norm(spec[k]) / wsum2;
            if (erb_of[k] >= 0) erb_acc[std::size_t(erb_of[k])] += p;
            if (band_of[k] >= 0) band_acc[std::size_t(band_of[k])] += p;
        }
        double total = 0.0;
        for (int b = 0; b < kMaskingBands; ++b) out.erb[t * kMaskingBands + std::size_t(b)] = float(erb_acc[std::size_t(b)]);
        for (std::size_t b = 0; b < kMixBands; ++b) {
            out.band8[t * kMixBands + b] = float(band_acc[b]);
            total += band_acc[b];
        }
        out.total[t] = float(total);
    }
    return true;
}

BandWindows band_windows(const Spectrogram& s) {
    BandWindows w;
    if (s.frames == 0) return w;
    w.windows = s.frames < kWinFrames ? 1 : (s.frames - kWinFrames) / kWinHop + 1;
    w.e.assign(w.windows * kMixBands, 0.0);
    w.total.assign(w.windows, 0.0);
    for (std::size_t i = 0; i < w.windows; ++i) {
        const std::size_t t0 = i * kWinHop;
        const std::size_t t1 = std::min(t0 + kWinFrames, s.frames);
        for (std::size_t t = t0; t < t1; ++t)
            for (std::size_t b = 0; b < kMixBands; ++b) w.e[i * kMixBands + b] += double(s.band8[t * kMixBands + b]);
        double tot = 0.0;
        for (std::size_t b = 0; b < kMixBands; ++b) {
            w.e[i * kMixBands + b] /= double(t1 - t0);
            tot += w.e[i * kMixBands + b];
        }
        w.total[i] = tot;
    }
    return w;
}

}  // namespace sonora::analyze::mixbalance

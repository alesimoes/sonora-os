// SPDX-License-Identifier: GPL-3.0-or-later
//
// The low-end programme of the plan's section 7: kick hits at 60 Hz, toms at
// 90 and 120 Hz, a bass line that moves between 41 and 98 Hz with gaps, and
// band-limited noise for the guitars. And the measures on it.
#pragma once

#include "m2_test.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/fft.h"

namespace m2_test {

constexpr double kFs = 48000.0;
constexpr double kHitSeconds = 0.15;  // what a hit window is

struct Programme {
    Chans x;
    std::vector<std::size_t> hits;  // first sample of each
};

inline std::vector<double> band(const std::vector<float>& x, double lo, double hi) {
    sonora::dsp::FilterSpec s[5];
    sonora::dsp::BiquadCoeffs c[4];
    sonora::dsp::butterworth_sections(4, true, lo, s);
    c[0] = sonora::dsp::design_matched(s[0], kFs);
    c[1] = sonora::dsp::design_matched(s[1], kFs);
    sonora::dsp::butterworth_sections(4, false, hi, s);
    c[2] = sonora::dsp::design_matched(s[0], kFs);
    c[3] = sonora::dsp::design_matched(s[1], kFs);
    sonora::dsp::BiquadState st[4];
    std::vector<double> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        double v = x[i];
        for (int k = 0; k < 4; ++k) v = st[k].tick(c[k], v);
        y[i] = v;
    }
    return y;
}

inline double power(const std::vector<double>& x, std::size_t from, std::size_t to) {
    double p = 0.0;
    for (std::size_t i = from; i < to; ++i) p += x[i] * x[i];
    return p / static_cast<double>(to - from);
}

// Power of x[from, end) between two frequencies, from averaged Hann spectra of
// 0.34 s: 6 Hz wide, with nothing from a louder neighbour, where the slopes of
// band() would read a hole in the spectrum as its edges.
inline double band_power(const std::vector<float>& x, double lo, double hi, std::size_t from = 0) {
    constexpr std::uint32_t kN = 16384;
    sonora::dsp::RealFft fft;
    if (!fft.prepare(kN)) return 0.0;
    std::vector<double> frame(kN);
    std::vector<std::complex<double>> bins(kN / 2 + 1);
    const auto first = static_cast<std::size_t>(std::ceil(lo * kN / kFs));
    const auto last = static_cast<std::size_t>(std::floor(hi * kN / kFs));
    double sum = 0.0;
    for (std::size_t at = from; at + kN <= x.size(); at += kN / 4) {
        for (std::uint32_t i = 0; i < kN; ++i) frame[i] = x[at + i] * (0.5 - 0.5 * std::cos(2.0 * kPi * i / kN));
        fft.forward(frame.data(), bins.data());
        for (std::size_t k = first; k <= last; ++k) sum += std::norm(bins[k]);
    }
    return sum;
}

inline Programme low_programme(double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Programme p;
    std::vector<double> sum(n, 0.0);
    // Guitars: noise from 150 Hz up, under the drums.
    const Chans raw = noise(n, 0.05, 77u, 1);
    const std::vector<double> guitars = band(raw[0], 150.0, 8000.0);
    const double notes[] = {41.2, 55.0, 65.4, 82.4, 98.0};
    double phase = 0.0, level = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto note = static_cast<std::size_t>(static_cast<double>(i) / kFs / 0.8);
        phase += 2.0 * kPi * notes[note % 5] / kFs;
        // 20 ms on the note's edges: a bass has no click there.
        level += ((note % 7 == 6 ? 0.0 : 0.12) - level) / (0.02 * kFs);
        sum[i] = guitars[i] + level * std::sin(phase);
    }
    const double tones[] = {60.0, 60.0, 90.0, 60.0, 120.0};
    std::size_t k = 0;
    for (double at = 0.4; at + 0.4 < seconds; at += 0.4, ++k) {
        const auto first = static_cast<std::size_t>(at * kFs);
        p.hits.push_back(first);
        for (std::size_t i = 0; i < 16800; ++i) {
            const double t = static_cast<double>(i) / kFs;
            sum[first + i] += 0.5 * std::exp(-t / 0.09) * std::sin(2.0 * kPi * tones[k % 5] * t);
        }
    }
    p.x = zeros(n);
    for (std::size_t i = 0; i < n; ++i) p.x[0][i] = p.x[1][i] = static_cast<float>(0.8 * sum[i]);
    return p;
}

// `x` moved earlier by `lag`: a processor's output on its input's clock.
inline Chans aligned(Chans x, std::size_t lag) {
    for (auto& c : x) c.erase(c.begin(), c.begin() + static_cast<std::ptrdiff_t>(lag));
    return x;
}

// Power of a band over the hit windows, or over everything between them.
inline double hit_power(const std::vector<double>& y, const std::vector<std::size_t>& hits, bool inside) {
    const auto len = static_cast<std::size_t>(kHitSeconds * kFs);
    double sum = 0.0;
    std::size_t n = 0;
    for (std::size_t h = 0; h + 1 < hits.size(); ++h) {
        const std::size_t from = inside ? hits[h] : hits[h] + 2 * len;
        const std::size_t to = inside ? hits[h] + len : hits[h + 1] - 480;
        for (std::size_t i = from; i < to && i < y.size(); ++i, ++n) sum += y[i] * y[i];
    }
    return n > 0 ? sum / static_cast<double>(n) : 0.0;
}

}  // namespace m2_test

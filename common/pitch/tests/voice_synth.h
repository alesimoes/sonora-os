// SPDX-License-Identifier: GPL-3.0-or-later
//
// A source-filter voice for the pitch-mark and PSOLA tests (ADR-0360 section
// 7), and the measurements those tests share. Nothing recorded.
//
// The voice is what TD-PSOLA assumes and what a real one is: a band-limited
// pulse at every glottal closure, a -12 dB/octave glottal tilt, the lips'
// +6 dB/octave radiation (a difference, so no DC, as no microphone signal
// has), and a cascade of two-pole resonators (Klatt, JASA 67(3), 1980). Its formants do not move
// with f0, its harmonics have the phases of one impulse response, and the
// time of every closure is known. (pitch_singer.h's vowel has scattered
// harmonic phases on purpose, to try the trackers; no overlap-add method
// keeps an envelope across such a cycle, and no throat makes one.)
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "sonora/pitch/tracker.h"

namespace voicesynth {

constexpr double kPi = 3.14159265358979323846;

struct Formant {
    double hz = 0.0;
    double bandwidth = 0.0;
};

// The two-formant vowel of the envelope bar: an open /a/.
inline std::vector<Formant> vowel_a() { return {{700.0, 90.0}, {1200.0, 110.0}}; }

struct Voice {
    std::vector<float> samples;
    std::vector<double> closures;  // sample time of every pulse, fractional
    double gain = 0.0;             // what the filtered pulses were multiplied by
};

// `f0_hz(t)` and `level(t)` (0 = silent) at t seconds. `scale` moves every
// resonance and the tilt together. With `gain` 0 the peak is set to 0.5 and
// the gain used is returned; pass it on to sing the same voice, pulse for
// pulse as loud, at another pitch.
inline Voice sing(double seconds, double rate, const std::function<double(double)>& f0_hz,
                  const std::function<double(double)>& level, const std::vector<Formant>& formants,
                  double scale = 1.0, double gain = 0.0) {
    const std::size_t n = std::size_t(seconds * rate);
    Voice v;
    std::vector<double> e(n, 0.0);
    constexpr int kHalf = 16;
    constexpr double kCut = 0.9;
    double phase = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = double(i) / rate;
        const double step = f0_hz(t) / rate;
        phase += step;
        if (phase < 1.0) continue;
        phase -= 1.0;
        const double at = double(i) + 1.0 - phase / step;
        const double amp = level(t);
        if (amp <= 0.0) continue;
        v.closures.push_back(at);
        const long centre = long(std::floor(at));
        for (long m = centre - kHalf + 1; m <= centre + kHalf; ++m) {
            if (m < 0 || m >= long(n)) continue;
            const double d = double(m) - at;
            const double sinc = std::fabs(d) < 1e-9 ? 1.0 : std::sin(kPi * kCut * d) / (kPi * kCut * d);
            e[std::size_t(m)] += amp * kCut * sinc * (0.5 + 0.5 * std::cos(kPi * d / kHalf));
        }
    }
    // Glottal tilt: two poles at 400 Hz; then the radiation.
    const double a = std::exp(-2.0 * kPi * 400.0 * scale / rate);
    double lp1 = 0.0, lp2 = 0.0, before = 0.0;
    for (double& s : e) {
        lp1 = (1.0 - a) * s + a * lp1;
        lp2 = (1.0 - a) * lp1 + a * lp2;
        s = lp2 - before;
        before = lp2;
    }
    for (const Formant& f : formants) {
        const double c = -std::exp(-2.0 * kPi * f.bandwidth * scale / rate);
        const double b = 2.0 * std::exp(-kPi * f.bandwidth * scale / rate) * std::cos(2.0 * kPi * f.hz * scale / rate);
        const double g = 1.0 - b - c;
        double y1 = 0.0, y2 = 0.0;
        for (double& s : e) {
            const double y = g * s + b * y1 + c * y2;
            y2 = y1, y1 = y;
            s = y;
        }
    }
    double peak = 1e-12;
    for (const double s : e) peak = std::max(peak, std::fabs(s));
    v.gain = gain > 0.0 ? gain : 0.5 / peak;
    v.samples.resize(n);
    for (std::size_t i = 0; i < n; ++i) v.samples[i] = float(v.gain * e[i]);
    return v;
}

// 1 inside [from, to] seconds with raised-cosine edges of `fade` seconds.
inline std::function<double(double)> note_level(double from, double to, double fade = 0.02) {
    return [=](double t) {
        if (t <= from || t >= to) return 0.0;
        const double edge = std::min(t - from, to - t) / fade;
        return edge >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(kPi * edge);
    };
}

// The contour a perfect tracker would return: voiced where level > 0.
inline sonora::pitch::Contour true_contour(std::size_t length, uint32_t rate,
                                           const std::function<double(double)>& f0_hz,
                                           const std::function<double(double)>& level) {
    sonora::pitch::Contour c;
    c.rate = rate;
    c.hop = rate / 200;
    c.length = length;
    c.frames.resize(length / c.hop + 1);
    for (std::size_t i = 0; i < c.frames.size(); ++i) {
        const double t = double(i * c.hop) / rate;
        c.frames[i].voiced = level(t) > 0.05;
        c.frames[i].confidence = c.frames[i].voiced ? 1.0f : 0.0f;
        c.frames[i].cents = float(sonora::pitch::hz_to_cents(f0_hz(t), c.a4_hz));
    }
    return c;
}

// The Hann-weighted component of x at `hz` around sample `centre`, over
// `width` samples: amplitude and phase of that partial.
inline std::complex<double> partial(const std::vector<float>& x, double rate, double hz, double centre,
                                    double width) {
    std::complex<double> sum = 0.0;
    double norm = 0.0;
    const long lo = long(centre - width / 2), hi = long(centre + width / 2);
    for (long i = std::max(0L, lo); i <= hi && i < long(x.size()); ++i) {
        const double w = 0.5 + 0.5 * std::cos(2.0 * kPi * (double(i) - centre) / width);
        sum += w * double(x[std::size_t(i)]) * std::polar(1.0, -2.0 * kPi * hz * double(i) / rate);
        norm += w;
    }
    return 2.0 * sum / norm;
}

// f0 in cents against `nominal_hz`, one value each 5 ms between the frame
// before and the frame at it, from the phase advance of the fundamental
// (window of four nominal periods). Frames from `from` to `to` seconds.
inline std::vector<double> f0_cents(const std::vector<float>& x, double rate, double nominal_hz, double from,
                                    double to) {
    std::vector<double> cents;
    const double hop = 0.005 * rate, width = 4.0 * rate / nominal_hz;
    double prev = 0.0;
    bool have = false;
    for (double at = from * rate; at <= to * rate; at += hop) {
        const double phase = std::arg(partial(x, rate, nominal_hz, at, width));
        if (have) {
            double d = phase - prev;
            d -= 2.0 * kPi * std::floor(d / (2.0 * kPi) + 0.5);
            const double hz = nominal_hz + d * rate / (2.0 * kPi * hop);
            cents.push_back(1200.0 * std::log2(hz / nominal_hz));
        }
        prev = phase, have = true;
    }
    return cents;
}

// RMS level in dB under a 20 ms Hann window, one value each 2 ms.
inline std::vector<double> level_db(const std::vector<float>& x, double rate, double from, double to) {
    std::vector<double> out;
    const double width = 0.02 * rate;
    for (double at = from * rate; at <= to * rate; at += 0.002 * rate) {
        double sum = 0.0, norm = 0.0;
        for (long i = long(at - width / 2); i <= long(at + width / 2); ++i) {
            if (i < 0 || i >= long(x.size())) continue;
            const double w = 0.5 + 0.5 * std::cos(2.0 * kPi * (double(i) - at) / width);
            sum += w * double(x[std::size_t(i)]) * double(x[std::size_t(i)]);
            norm += w;
        }
        out.push_back(10.0 * std::log10(sum / norm + 1e-20));
    }
    return out;
}

// The largest second difference between `from` and `to` seconds: what a
// click is, a break in the waveform's curvature.
inline double sharpest(const std::vector<float>& x, double rate, double from, double to) {
    double worst = 0.0;
    for (std::size_t i = std::max<std::size_t>(1, std::size_t(from * rate)); i + 1 < x.size() && double(i) < to * rate; ++i) {
        worst = std::max(worst, std::fabs(double(x[i + 1]) - 2.0 * double(x[i]) + double(x[i - 1])));
    }
    return worst;
}

// Harmonic amplitudes in dB of a steady note of fundamental `hz`, harmonics
// 1 .. count, measured over `width` seconds around `centre` seconds.
inline std::vector<double> harmonics_db(const std::vector<float>& x, double rate, double hz, double centre,
                                        double width, int count) {
    std::vector<double> db;
    for (int k = 1; k <= count; ++k) {
        db.push_back(20.0 * std::log10(std::abs(partial(x, rate, hz * k, centre * rate, width * rate)) + 1e-12));
    }
    return db;
}

// Harmonics-to-noise ratio in dB of the same stretch: the power of the
// harmonics below Nyquist against what is left of the windowed power.
inline double hnr_db(const std::vector<float>& x, double rate, double hz, double centre, double width) {
    const double mean = std::abs(partial(x, rate, 0.0, centre * rate, width * rate)) / 2.0;
    double harmonic = mean * mean;
    for (int k = 1; hz * k < 0.45 * rate; ++k) {
        const double a = std::abs(partial(x, rate, hz * k, centre * rate, width * rate));
        harmonic += 0.5 * a * a;
    }
    // The Hann-squared-weighted power the partials are measured against.
    double total = 0.0, norm = 0.0;
    const double c = centre * rate, w = width * rate;
    for (long i = long(c - w / 2); i <= long(c + w / 2); ++i) {
        if (i < 0 || i >= long(x.size())) continue;
        const double h = 0.5 + 0.5 * std::cos(2.0 * kPi * (double(i) - c) / w);
        total += h * double(x[std::size_t(i)]) * double(x[std::size_t(i)]);
        norm += h;
    }
    total /= norm;
    return 10.0 * std::log10(harmonic / std::max(total - harmonic, 1e-20));
}

// The fundamental of a steady stretch, refined from `near_hz` by the phase
// advance of its first partial over the stretch.
inline double steady_hz(const std::vector<float>& x, double rate, double near_hz, double centre, double width) {
    const std::vector<double> c = f0_cents(x, rate, near_hz, centre - width / 2, centre + width / 2);
    double sum = 0.0;
    for (const double v : c) sum += v;
    return near_hz * std::exp2(sum / double(std::max<std::size_t>(1, c.size())) / 1200.0);
}

}  // namespace voicesynth

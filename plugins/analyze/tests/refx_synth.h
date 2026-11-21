// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tiny synthetic stems for the reference FX descriptor tests: seeded noise,
// noise bursts, a reverb tail of exponentially decaying noise, a swept
// delayed copy. Nothing recorded, nothing licensed; every truth is known.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/analyze/refx_pipeline.h"
#include "sonora/dsp/fft.h"

namespace refx_synth {

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

// xorshift64*, uniform in [-1, 1): the same stream on every compiler.
class Noise {
public:
    explicit Noise(std::uint64_t seed) : s_(seed * 2685821657736338717ull + 88172645463325252ull) {}
    double next() {
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        const std::uint64_t v = s_ * 2685821657736338717ull;
        return double(v >> 11) / double(1ull << 52) - 1.0;
    }

private:
    std::uint64_t s_;
};

inline std::vector<double> noise(std::size_t n, std::uint64_t seed) {
    Noise g(seed);
    std::vector<double> x(n);
    for (double& v : x) v = g.next();
    return x;
}

// Linear convolution through the FFT.
inline std::vector<double> convolve(const std::vector<double>& a, const std::vector<double>& b) {
    const std::size_t n = a.size() + b.size() - 1;
    std::size_t size = 4;
    while (size < n) size <<= 1;
    sonora::dsp::Fft fft;
    fft.prepare(static_cast<std::uint32_t>(size));
    std::vector<std::complex<double>> fa(size), fb(size);
    for (std::size_t i = 0; i < a.size(); ++i) fa[i] = a[i];
    for (std::size_t i = 0; i < b.size(); ++i) fb[i] = b[i];
    fft.forward(fa.data());
    fft.forward(fb.data());
    for (std::size_t i = 0; i < size; ++i) fa[i] *= fb[i];
    fft.inverse(fa.data());
    std::vector<double> out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = fa[i].real();
    return out;
}

// Noise bursts of `burst_s` every `period_s`: the notes whose tails the
// reverb descriptor reads.
inline std::vector<double> bursts(double seconds, double burst_s, double period_s, std::uint64_t seed) {
    const std::size_t n = static_cast<std::size_t>(seconds * kRate);
    auto x = noise(n, seed);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = std::fmod(double(i) / kRate, period_s);
        if (t >= burst_s) x[i] = 0.0;
    }
    return x;
}

// Reverb tail: noise whose envelope falls 60 dB in rt60_s (an exponentially
// decaying noise impulse response, the standard synthetic room).
inline std::vector<double> tail(double rt60_s, std::uint64_t seed, double len_s = -1.0) {
    const std::size_t n = static_cast<std::size_t>((len_s > 0.0 ? len_s : 1.3 * rt60_s) * kRate);
    auto h = noise(n, seed);
    for (std::size_t i = 0; i < n; ++i) h[i] *= std::pow(10.0, -3.0 * double(i) / (rt60_s * kRate));
    return h;
}

inline std::vector<float> to_float(const std::vector<double>& x, std::size_t n, double gain = 1.0) {
    std::vector<float> y(n, 0.0f);
    for (std::size_t i = 0; i < n && i < x.size(); ++i) y[i] = float(gain * x[i]);
    return y;
}

inline sonora::analyze::RefxStemAudio stem(std::vector<float> l, std::vector<float> r, double leak_db = -40.0) {
    sonora::analyze::RefxStemAudio s;
    s.role = sonora::analyze::RefxRole::Vocal;
    s.audio.left = std::move(l);
    s.audio.right = std::move(r);
    s.audio.sample_rate = kRate;
    s.leak_db = leak_db;
    s.confidence = 1.0;
    return s;
}

inline double param(const sonora::analyze::RefxEffect& e, const char* id, double missing = -1e9) {
    for (const auto& p : e.params)
        if (p.id == id) return p.value;
    return missing;
}

// x + a * x(t - d(t)), d(t) = base_ms + depth_ms * sin(2 pi rate t); linear
// interpolation (adequate for broadband noise at 48 kHz in a test).
inline std::vector<double> chorus(const std::vector<double>& x, double a, double base_ms, double depth_ms,
                                  double rate_hz) {
    std::vector<double> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / kRate;
        const double d = (base_ms + depth_ms * std::sin(2.0 * kPi * rate_hz * t)) * 1e-3 * kRate;
        const double pos = double(i) - d;
        double wet = 0.0;
        if (pos >= 0.0) {
            const std::size_t k = static_cast<std::size_t>(pos);
            const double f = pos - double(k);
            wet = x[k] * (1.0 - f) + x[k + 1] * f;
        }
        y[i] = x[i] + a * wet;
    }
    return y;
}

}  // namespace refx_synth

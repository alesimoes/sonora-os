// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic signals for the measurement tests (plan finisher.role_rack, A1):
// seeded white and pink noise, sines, RBJ filters with their exact response,
// and a request builder. Deterministic: the same bytes on every compiler.
#pragma once

#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "sonora/analyze/measure/measure.h"
#include "sonora/analyze/measure/measure_report.h"

namespace mt {

inline int& failures() {
    static int n = 0;
    return n;
}

inline void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures();
    }
}

inline bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

inline bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

// The test length of a noise signal: long enough for 1/6-octave bands above
// 200 Hz to settle within a dB, shorter in the CI quick mode.
inline double noise_seconds() { return quick() ? 12.0 : 30.0; }

class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    double uniform() {   // [-1, 1)
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        return static_cast<double>((s_ * 0x2545F4914F6CDD1Dull) >> 11) / 4503599627370496.0 - 1.0;
    }

private:
    std::uint64_t s_;
};

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    // Robert Bristow-Johnson's cookbook peaking EQ.
    static Biquad peaking(double fs, double f0, double q, double gain_db) {
        const double A = std::pow(10.0, gain_db / 40.0), w = 2.0 * M_PI * f0 / fs;
        const double al = std::sin(w) / (2.0 * q), c = std::cos(w);
        const double a0 = 1.0 + al / A;
        Biquad b;
        b.b0 = (1.0 + al * A) / a0;
        b.b1 = -2.0 * c / a0;
        b.b2 = (1.0 - al * A) / a0;
        b.a1 = -2.0 * c / a0;
        b.a2 = (1.0 - al / A) / a0;
        return b;
    }
    static Biquad highpass(double fs, double f0, double q) {
        const double w = 2.0 * M_PI * f0 / fs, al = std::sin(w) / (2.0 * q), c = std::cos(w);
        const double a0 = 1.0 + al;
        Biquad b;
        b.b0 = (1.0 + c) / 2.0 / a0;
        b.b1 = -(1.0 + c) / a0;
        b.b2 = (1.0 + c) / 2.0 / a0;
        b.a1 = -2.0 * c / a0;
        b.a2 = (1.0 - al) / a0;
        return b;
    }
    double run(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    // |H| in dB at f, from the coefficients (the exact response).
    double response_db(double fs, double f) const {
        const double w = 2.0 * M_PI * f / fs;
        const std::complex<double> z1i = std::polar(1.0, -w), z2i = std::polar(1.0, -2.0 * w);
        const auto num = b0 + b1 * z1i + b2 * z2i, den = 1.0 + a1 * z1i + a2 * z2i;
        return 20.0 * std::log10(std::abs(num / den));
    }
};

// Paul Kellet's economy pink filter on seeded white: -3 dB/octave to within
// 0.05 dB over 10 Hz - 20 kHz, so every 1/6-octave band holds equal power.
inline std::vector<float> pink(double seconds, int rate, std::uint64_t seed, double rms) {
    Rng rng(seed);
    const std::size_t n = static_cast<std::size_t>(seconds * rate);
    std::vector<float> x(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, e = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = rng.uniform();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
        x[i] = static_cast<float>(p);
        e += p * p;
    }
    const double g = rms / std::sqrt(e / static_cast<double>(n));
    for (float& v : x) v = static_cast<float>(v * g);
    return x;
}

inline std::vector<float> sine(double seconds, int rate, double hz, double amp) {
    std::vector<float> x(static_cast<std::size_t>(seconds * rate));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(amp * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / rate));
    return x;
}

inline std::vector<float> through(std::vector<float> x, Biquad f) {
    for (float& v : x) v = static_cast<float>(f.run(v));
    return x;
}

inline std::vector<float> interleave(const std::vector<float>& l, const std::vector<float>& r) {
    std::vector<float> o(l.size() * 2);
    for (std::size_t i = 0; i < l.size(); ++i) {
        o[2 * i] = l[i];
        o[2 * i + 1] = r[i];
    }
    return o;
}

inline std::vector<float> scaled(std::vector<float> x, double g) {
    for (float& v : x) v = static_cast<float>(v * g);
    return x;
}

inline std::vector<float> summed(const std::vector<float>& a, const std::vector<float>& b) {
    std::vector<float> o(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) o[i] = a[i] + b[i];
    return o;
}

// A request over interleaved samples held by the caller.
inline sonora::analyze::measure::MeasureRequest request(
    const std::vector<float>& interleaved, int channels, int rate, const std::string& source,
    std::vector<sonora::analyze::measure::Section> sections = {}) {
    sonora::analyze::measure::MeasureRequest r;
    r.source = source;
    r.audio.samples = interleaved.data();
    r.audio.channels = channels;
    r.audio.frames = static_cast<long long>(interleaved.size() / channels);
    r.audio.sample_rate = rate;
    r.sections = std::move(sections);
    return r;
}

// The report passes the contract validator, through the text a CLI writes.
inline bool valid(const sonora::analyze::measure::MeasureReport& r, const std::string& what) {
    std::string text, error;
    sonora::analyze::measure::MeasureReport back;
    const bool ok = sonora::analyze::measure::write_report(r, text, error) &&
                    sonora::analyze::measure::read_report(text, back, error);
    check(ok, what + ": report passes the validator (" + error + ")");
    return ok;
}

inline int strongest_band(const sonora::analyze::measure::MeasureReport& r) {
    int best = 0;
    for (std::size_t i = 1; i < r.bands.size(); ++i)
        if (r.bands[i].level_db > r.bands[best].level_db) best = static_cast<int>(i);
    return best;
}

}  // namespace mt

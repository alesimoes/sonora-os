// SPDX-License-Identifier: GPL-3.0-or-later
//
// The few parts both factory drums are made of. Private to the generator.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/drumkit/kit.h"
#include "sonora/dsp/biquad.h"

namespace sonora::drumkit::factory {

constexpr double kRate = static_cast<double>(kKitRate);
constexpr double kTwoPi = 6.283185307179586;

// One hit to render. `hardness` 0..1 is how hard it was struck: a harder
// stroke is brighter and bends further in pitch, not only louder.
struct Stroke {
    double hardness = 1.0;
    std::uint32_t round_robin = 0;
    std::uint32_t seed = 1;
};

// Marsaglia's xorshift32 ("Xorshift RNGs", J. Stat. Software 8(14), 2003).
// Our own so that the samples do not depend on a library's distributions.
class Noise {
public:
    explicit Noise(std::uint32_t seed) : x_(seed != 0 ? seed : 1u) {}
    double next() {
        x_ ^= x_ << 13;
        x_ ^= x_ >> 17;
        x_ ^= x_ << 5;
        return static_cast<double>(x_) / 2147483648.0 - 1.0;
    }

private:
    std::uint32_t x_;
};

class Filter {
public:
    Filter(dsp::Shape shape, double freq_hz, double q = 0.7071067811865476) {
        dsp::FilterSpec s;
        s.shape = shape;
        s.freq_hz = freq_hz;
        s.q = q;
        c_ = dsp::design_matched(s, kRate);
    }
    double tick(double x) { return state_.tick(c_, x); }

private:
    dsp::BiquadCoeffs c_;
    dsp::BiquadState state_;
};

// A linear rise over `attack_s`, then an exponential fall of time constant
// `tau_s`. The rise keeps a stroke from starting with a step.
inline double envelope(double t, double attack_s, double tau_s) {
    const double rise = t < attack_s ? t / attack_s : 1.0;
    return rise * std::exp(-t / tau_s);
}

// The phase of a sine whose pitch starts `bend_hz` above `f_hz` and settles
// with time constant `bend_s`: the integral of that frequency. A struck head
// is stretched and so sounds sharp at first.
inline double bent_phase(double t, double f_hz, double bend_hz, double bend_s) {
    return kTwoPi * (f_hz * t + bend_hz * bend_s * (1.0 - std::exp(-t / bend_s)));
}

// tanh saturation with unit gain at full scale: adds density to the body.
// Only fed low-frequency material, whose harmonics stay far below Nyquist.
inline double drive(double x, double k) { return std::tanh(k * x) / std::tanh(k); }

// Raised-cosine fade of the last `fade_s`, then the peak set to `peak`.
inline void finish(std::vector<float>& a, double fade_s, double peak) {
    const std::size_t n = a.size();
    const std::size_t fade = static_cast<std::size_t>(fade_s * kRate);
    for (std::size_t i = n > fade ? n - fade : 0; i < n; ++i) {
        const double p = static_cast<double>(n - 1 - i) / static_cast<double>(fade);
        a[i] = static_cast<float>(a[i] * (0.5 - 0.5 * std::cos(0.5 * kTwoPi * p)));
    }
    double m = 0.0;
    for (float v : a) m = std::fmax(m, std::fabs(static_cast<double>(v)));
    if (m > 0.0)
        for (float& v : a) v = static_cast<float>(v * (peak / m));
}

std::vector<float> render_kick(const Stroke& stroke, double peak);
std::vector<float> render_snare(const Stroke& stroke, double peak);

}  // namespace sonora::drumkit::factory

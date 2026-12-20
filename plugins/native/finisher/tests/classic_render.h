// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Classic engine's freeze (plan finisher.role_rack, section 00): the
// deterministic signals and the render the golden and state tests share.
// The generators are self-contained integer LCGs and closed-form waves, so
// the input does not depend on a standard library's distributions.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/finisher/processor.h"
#include "sonora/native/processor.h"

namespace classic_test {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kBlock = 256;
constexpr double kPi = 3.14159265358979323846;

// Planar: ch[c][i].
using Planar = std::vector<std::vector<float>>;

enum class Signal { Noise, Sweep, Transients };
inline const char* signal_name(Signal s) {
    return s == Signal::Noise ? "noise" : s == Signal::Sweep ? "sweep" : "transients";
}

class Lcg {
public:
    explicit Lcg(std::uint64_t seed) : s_(seed) {}
    // Uniform in [-1, 1).
    double next() {
        s_ = s_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(s_ >> 11) * (2.0 / 9007199254740992.0) - 1.0;
    }

private:
    std::uint64_t s_;
};

inline Planar make_signal(Signal s, std::uint32_t channels, std::size_t n) {
    Planar x(channels, std::vector<float>(n, 0.0f));
    for (std::uint32_t c = 0; c < channels; ++c) {
        Lcg rng(1234u + 77u * c + 1000u * static_cast<unsigned>(s));
        double phase = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / kRate;
            double v = 0.0;
            if (s == Signal::Noise) {
                v = 0.15 * rng.next();
            } else if (s == Signal::Sweep) {
                // Exponential 30 Hz -> 16 kHz over the length; R a quarter turn later.
                const double f = 30.0 * std::pow(16000.0 / 30.0, static_cast<double>(i) / n);
                phase += 2.0 * kPi * f / kRate;
                v = 0.3 * std::sin(phase + 0.5 * kPi * c);
            } else {
                // A kick-like thump and a noise click every 250 ms.
                const double k = std::fmod(t, 0.25);
                v = 0.6 * std::exp(-k * 30.0) * std::sin(2.0 * kPi * 55.0 * k) +
                    0.25 * std::exp(-k * 400.0) * rng.next();
            }
            x[c][i] = static_cast<float>(v);
        }
    }
    return x;
}

// Renders x through p (already set up) in fixed blocks; same layout back.
inline Planar render(sonora::native::Processor& p, const Planar& x) {
    const auto channels = static_cast<std::uint32_t>(x.size());
    const std::size_t n = x[0].size();
    Planar y(channels, std::vector<float>(n, 0.0f));
    if (!p.prepare(kRate, kBlock, channels)) return {};
    const sonora::native::Transport tr;
    std::vector<const float*> ip(channels);
    std::vector<float*> op(channels);
    for (std::size_t at = 0; at < n; at += kBlock) {
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - at));
        for (std::uint32_t c = 0; c < channels; ++c) {
            ip[c] = x[c].data() + at;
            op[c] = y[c].data() + at;
        }
        p.process(sonora::native::AudioBuffers{ip.data(), op.data(), nullptr, channels, 0, frames}, nullptr, 0, tr);
    }
    return y;
}

}  // namespace classic_test

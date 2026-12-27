// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Tube Drive (neural) tests share: the check macro, a processor
// that never meets the class-E refusal on a loaded test machine, and one
// way to run a signal through it in host-sized blocks.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/native/tubeneural.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace tubeneural_test {

constexpr std::uint32_t kBlock = 128;
constexpr double kPi = 3.141592653589793;

// The budget is a property of the machine, measured by its own test; every
// other test wants the network loaded whatever else the machine is doing.
inline std::unique_ptr<sonora::native::TubeNeural> make_loaded(double rate, std::uint32_t channels) {
    auto p = sonora::native::make_tubeneural();
    p->set_budget(sonora::native::tubeneural::Budget{1e12, 1e12});
    if (!p->prepare(rate, kBlock, channels) || !p->status().loaded) return nullptr;
    return p;
}

inline std::vector<float> sine(double hz, double rate, double amplitude, std::size_t frames) {
    std::vector<float> v(frames);
    for (std::size_t i = 0; i < frames; ++i)
        v[i] = static_cast<float>(amplitude * std::sin(2.0 * kPi * hz * static_cast<double>(i) / rate));
    return v;
}

// `in` on every channel, in kBlock blocks; returns channel 0.
inline std::vector<float> run(sonora::native::Processor& p, const std::vector<float>& in, std::uint32_t channels) {
    std::vector<float> out(in.size());
    std::vector<float> a(kBlock), b(kBlock);
    for (std::size_t pos = 0; pos < in.size(); pos += kBlock) {
        const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, in.size() - pos));
        std::copy(in.begin() + static_cast<std::ptrdiff_t>(pos), in.begin() + static_cast<std::ptrdiff_t>(pos + n),
                  a.begin());
        b = a;
        const float* ins[2] = {a.data(), b.data()};
        float* outs[2] = {a.data(), b.data()};
        p.process(sonora::native::AudioBuffers{ins, outs, nullptr, channels, 0, n}, nullptr, 0,
                  sonora::native::Transport{});
        std::copy(a.begin(), a.begin() + n, out.begin() + static_cast<std::ptrdiff_t>(pos));
    }
    return out;
}

// `l` and `r` on the two channels of a stereo instance, in kBlock blocks;
// both come back in place.
inline void run_stereo(sonora::native::Processor& p, std::vector<float>& l, std::vector<float>& r) {
    for (std::size_t pos = 0; pos + kBlock <= l.size() && pos + kBlock <= r.size(); pos += kBlock) {
        const float* ins[2] = {l.data() + pos, r.data() + pos};
        float* outs[2] = {l.data() + pos, r.data() + pos};
        p.process(sonora::native::AudioBuffers{ins, outs, nullptr, 2, 0, kBlock}, nullptr, 0,
                  sonora::native::Transport{});
    }
}

inline double largest_difference(const std::vector<float>& x, const std::vector<float>& y) {
    double w = 0.0;
    for (std::size_t i = 0; i < x.size() && i < y.size(); ++i)
        w = std::max(w, std::fabs(static_cast<double>(x[i]) - static_cast<double>(y[i])));
    return w;
}

inline double rms(const std::vector<float>& x, std::size_t from) {
    double s = 0.0;
    for (std::size_t i = from; i < x.size(); ++i) s += static_cast<double>(x[i]) * x[i];
    return x.size() > from ? std::sqrt(s / static_cast<double>(x.size() - from)) : 0.0;
}

}  // namespace tubeneural_test

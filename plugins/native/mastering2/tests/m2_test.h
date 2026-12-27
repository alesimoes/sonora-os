// SPDX-License-Identifier: GPL-3.0-or-later
//
// Helpers the mastering console's tests share: CHECK, signals from fixed
// seeds, a render in blocks with events, and level measures.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "sonora/native/processor.h"

namespace m2_test {

inline int g_failed = 0;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++m2_test::g_failed;                                                 \
        }                                                                        \
    } while (0)

inline int finish(const char* name) {
    if (g_failed == 0) std::printf("%s: ok\n", name);
    else std::printf("%s: %d check(s) failed\n", name, g_failed);
    return g_failed == 0 ? 0 : 1;
}

constexpr double kPi = 3.14159265358979323846;
using Chans = std::vector<std::vector<float>>;

struct Ev {
    std::uint64_t frame;
    std::uint32_t index;
    float value;
};

inline Chans zeros(std::size_t n, std::size_t channels = 2) { return Chans(channels, std::vector<float>(n, 0.0f)); }

// xorshift32, one generator per signal.
class Noise {
public:
    explicit Noise(std::uint32_t seed) : s_(seed != 0 ? seed : 1u) {}
    double next() {
        s_ ^= s_ << 13;
        s_ ^= s_ >> 17;
        s_ ^= s_ << 5;
        return static_cast<double>(s_) / 2147483648.0 - 1.0;
    }

private:
    std::uint32_t s_;
};

inline Chans noise(std::size_t n, double peak, std::uint32_t seed, std::size_t channels = 2) {
    Chans x = zeros(n, channels);
    for (std::size_t c = 0; c < channels; ++c) {
        Noise g(seed + static_cast<std::uint32_t>(c) * 7919u);
        for (float& v : x[c]) v = static_cast<float>(peak * g.next());
    }
    return x;
}

inline Chans render(sonora::native::Processor& p, const Chans& in, std::uint32_t block = 128,
                    const std::vector<Ev>& events = {}, bool offline = false) {
    Chans out = zeros(in[0].size(), in.size());
    std::size_t e = 0;
    std::vector<sonora::native::ParamEvent> ev;
    sonora::native::Transport t;
    t.offline = offline;
    for (std::size_t at = 0; at < in[0].size(); at += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in[0].size() - at));
        ev.clear();
        while (e < events.size() && events[e].frame < at + n) {
            ev.push_back({static_cast<std::uint32_t>(events[e].frame - at), events[e].index, events[e].value});
            ++e;
        }
        const float* ip[2] = {in[0].data() + at, in.size() > 1 ? in[1].data() + at : nullptr};
        float* op[2] = {out[0].data() + at, out.size() > 1 ? out[1].data() + at : nullptr};
        const sonora::native::AudioBuffers b{ip, op, nullptr, static_cast<std::uint32_t>(in.size()), 0, n};
        p.process(b, ev.data(), static_cast<std::uint32_t>(ev.size()), t);
    }
    return out;
}

// Largest |a[i + lag] - b[i]| over i in [from, to), every channel.
inline double max_diff(const Chans& a, const Chans& b, std::size_t lag, std::size_t from = 0,
                       std::size_t to = SIZE_MAX) {
    double w = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c) {
        for (std::size_t i = from; i < std::min(to, b[c].size()) && i + lag < a[c].size(); ++i) {
            w = std::max(w, std::fabs(static_cast<double>(a[c][i + lag]) - b[c][i]));
        }
    }
    return w;
}

inline double peak(const std::vector<float>& x) {
    double p = 0.0;
    for (const float v : x) p = std::max(p, std::fabs(static_cast<double>(v)));
    return p;
}

inline double db(double power) { return 10.0 * std::log10(power + 1e-30); }

// Power of x[from, to) at one frequency (Hann window, a DFT bin).
inline double tone_power(const std::vector<float>& x, double fs, double hz, std::size_t from, std::size_t to) {
    std::complex<double> sum = 0.0;
    double gain = 0.0;
    const double n = static_cast<double>(to - from);
    for (std::size_t i = from; i < to; ++i) {
        const double k = static_cast<double>(i - from);
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * k / n);
        sum += w * static_cast<double>(x[i]) * std::polar(1.0, -2.0 * kPi * hz * k / fs);
        gain += w;
    }
    return 2.0 * std::norm(sum / gain);
}

}  // namespace m2_test

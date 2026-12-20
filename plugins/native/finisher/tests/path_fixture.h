// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the path tests share: a base that is the input delayed by the
// budget (the Finisher core's latency, as a pure delay: its linear-phase
// FIR has no other phase), and a render of base + paths in blocks.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "sonora/finisher/modern/path_runner.h"

namespace path_test {

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;
using Planar = std::vector<std::vector<float>>;

inline Planar zeros(std::uint32_t channels, std::size_t n) { return Planar(channels, std::vector<float>(n, 0.0f)); }

inline Planar sine(std::uint32_t channels, std::size_t n, double hz, double amp) {
    Planar x = zeros(channels, n);
    for (std::uint32_t c = 0; c < channels; ++c)
        for (std::size_t i = 0; i < n; ++i) x[c][i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / kRate));
    return x;
}

// Deterministic white-ish noise (LCG), different per channel.
inline Planar noise(std::uint32_t channels, std::size_t n, double amp) {
    Planar x = zeros(channels, n);
    for (std::uint32_t c = 0; c < channels; ++c) {
        std::uint64_t s = 99u + 31u * c;
        for (std::size_t i = 0; i < n; ++i) {
            s = s * 6364136223846793005ULL + 1442695040888963407ULL;
            x[c][i] = static_cast<float>(amp * (static_cast<double>(s >> 11) * (2.0 / 9007199254740992.0) - 1.0));
        }
    }
    return x;
}

inline Planar delayed(const Planar& x, std::uint32_t d) {
    Planar y = zeros(static_cast<std::uint32_t>(x.size()), x[0].size());
    for (std::size_t c = 0; c < x.size(); ++c)
        for (std::size_t i = d; i < x[c].size(); ++i) y[c][i] = x[c][i - d];
    return y;
}

// base + the runner's paths, `block` frames per call.
template <typename Runner>
Planar render_sum(Runner& r, const Planar& x, std::uint32_t budget, std::uint32_t block) {
    Planar y = delayed(x, budget);
    const auto ch = static_cast<std::uint32_t>(x.size());
    for (std::size_t at = 0; at < x[0].size(); at += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x[0].size() - at));
        const float* in[2] = {x[0].data() + at, x[ch > 1 ? 1 : 0].data() + at};
        float* out[2] = {y[0].data() + at, y[ch > 1 ? 1 : 0].data() + at};
        r.process(in, out, n);
    }
    return y;
}

inline double rms(const std::vector<float>& v, std::size_t from) {
    double s = 0.0;
    for (std::size_t i = from; i < v.size(); ++i) s += static_cast<double>(v[i]) * v[i];
    return std::sqrt(s / static_cast<double>(v.size() - from));
}

inline bool all_finite(const Planar& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v)) return false;
    return true;
}

}  // namespace path_test

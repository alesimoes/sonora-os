// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_sources.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sonora::analyze::refx {

namespace {

// xorshift64*: the same stream on every compiler and standard library, so a
// seed gives the same report everywhere (plan T6).
class Noise {
public:
    explicit Noise(std::uint64_t seed) : s_(seed * 2685821657736338717ull + 88172645463325252ull) {}
    float next() {
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        const std::uint64_t v = s_ * 2685821657736338717ull;
        return float(double(v >> 11) / double(1ull << 52) - 1.0) * 0.5f;
    }

private:
    std::uint64_t s_;
};

std::vector<float> noise(std::size_t n, long long seed) {
    Noise g(static_cast<std::uint64_t>(seed));
    std::vector<float> x(n);
    for (float& v : x) v = g.next();
    return x;
}

}  // namespace

RefxStereo burst_train(double rate, long long seed, int bursts) {
    constexpr double kBurstS = 0.2, kSpacingS = 2.4, kTailS = 1.6, kFadeS = 0.005;
    RefxStereo s;
    s.sample_rate = rate;
    const std::size_t n = static_cast<std::size_t>((kSpacingS * (bursts - 1) + kBurstS + kTailS + 0.3) * rate);
    s.left.assign(n, 0.0f);
    const std::vector<float> src = noise(n, seed);
    const std::size_t len = static_cast<std::size_t>(kBurstS * rate);
    const std::size_t fade = static_cast<std::size_t>(kFadeS * rate);
    for (int b = 0; b < bursts; ++b) {
        const std::size_t at = static_cast<std::size_t>((0.3 + kSpacingS * b) * rate);
        for (std::size_t i = 0; i < len && at + i < n; ++i) {
            // A short fade at both ends: a hard edge would be a click, and
            // its spectrum is not the stem's.
            const double g = std::min(1.0, double(std::min(i, len - i)) / double(fade));
            s.left[at + i] = src[at + i] * float(g);
        }
    }
    s.right = s.left;
    return s;
}

RefxStereo steady_noise(double rate, long long seed, double seconds) {
    RefxStereo s;
    s.sample_rate = rate;
    s.left = noise(static_cast<std::size_t>(seconds * rate), seed);
    s.right = s.left;
    return s;
}

RefxStereo wide_noise(double rate, long long seed, double seconds) {
    RefxStereo s;
    s.sample_rate = rate;
    const std::size_t n = static_cast<std::size_t>(seconds * rate);
    s.left = noise(n, seed);
    s.right = noise(n, seed + 1);
    return s;
}

}  // namespace sonora::analyze::refx

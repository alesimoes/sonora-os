// SPDX-License-Identifier: GPL-3.0-or-later
//
// Small offline pieces of the harmony render: a seeded RNG that gives the
// same bytes on every compiler (std::uniform_* does not), the low cut, the
// short fade that keeps a placed note click-free, and an equal-power pan.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sonora::analyze::vocalglue {

// xorshift64*: deterministic across platforms (the humanise seed is part of
// the contract: same seed, same files).
class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    double uniform() {  // [-1, 1)
        s_ ^= s_ >> 12, s_ ^= s_ << 25, s_ ^= s_ >> 27;
        const std::uint64_t r = s_ * 0x2545f4914f6cdd1dull;
        return double(r >> 11) / 4503599627370496.0 - 1.0;
    }

private:
    std::uint64_t s_;
};

// Fourth-order Butterworth high-pass: two RBJ biquads (R. Bristow-Johnson,
// Audio EQ Cookbook) with the Q of each pole pair. A background voice has
// no use for the lead's chest and plosive energy, and 24 dB/oct keeps it
// out of the lead's way (ADR-0313 §2, low_cut_hz).
inline void highpass4(std::vector<float>& x, double rate, double hz) {
    constexpr double kPi = 3.14159265358979323846;
    const double qs[2] = {0.5411961, 1.3065630};
    const double w0 = 2.0 * kPi * std::min(hz, 0.45 * rate) / rate;
    for (double q : qs) {
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        const double b0 = (1.0 + cw) / 2.0 / a0, b1 = -(1.0 + cw) / a0, b2 = b0;
        const double a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
        double z1 = 0.0, z2 = 0.0;
        for (float& v : x) {
            const double in = v;
            const double out = b0 * in + z1;
            z1 = b1 * in - a1 * out + z2;
            z2 = b2 * in - a2 * out;
            v = static_cast<float>(out);
        }
    }
}

// Raised-cosine edge weight of a placed segment of `len` frames, `fade` frames
// at each end (never more than half the segment).
inline float edge_weight(std::size_t i, std::size_t len, std::size_t fade) {
    constexpr double kPi = 3.14159265358979323846;
    if (fade == 0) return 1.0f;
    const std::size_t d = std::min(i, len - 1 - i);
    if (d >= fade) return 1.0f;
    return static_cast<float>(0.5 - 0.5 * std::cos(kPi * (double(d) + 0.5) / double(fade)));
}

// Constant-power pan, -1 .. +1; the centre has unity gain on both sides.
inline void pan_gains(double pan, float& left, float& right) {
    constexpr double kPi = 3.14159265358979323846;
    const double a = (std::min(1.0, std::max(-1.0, pan)) + 1.0) * kPi / 4.0;
    left = static_cast<float>(std::sqrt(2.0) * std::cos(a));
    right = static_cast<float>(std::sqrt(2.0) * std::sin(a));
}

}  // namespace sonora::analyze::vocalglue

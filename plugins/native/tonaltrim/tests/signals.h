// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test signals and a block-cutting runner for the Tonal Trim tests. All
// synthetic and seeded: the same run gives the same samples.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "sonora/tonaltrim/core.h"

namespace tt_test {

constexpr double kPi = 3.14159265358979323846;

// xorshift64*: identical on every compiler and standard library, unlike
// std::normal_distribution.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed * 2685821657736338717ULL + 1) {}
    std::uint64_t next() {
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        return s_ * 2685821657736338717ULL;
    }
    double uniform() { return (next() >> 11) * (1.0 / 9007199254740992.0); }  // [0, 1)
    double white() { return 2.0 * uniform() - 1.0; }  // variance 1/3

private:
    std::uint64_t s_;
};

// Pink noise: P. Kellet's refined filter (-3 dB/oct within +-0.05 dB above
// 9.2 Hz at 44.1 kHz, public domain, musicdsp.org #76); at 48 kHz the
// poles shift by 9 %, under 0.1 dB of slope error over 30 Hz - 16 kHz.
class Pink {
public:
    explicit Pink(std::uint64_t seed) : rng_(seed) {}
    double next() {
        const double w = rng_.white();
        b_[0] = 0.99886 * b_[0] + w * 0.0555179;
        b_[1] = 0.99332 * b_[1] + w * 0.0750759;
        b_[2] = 0.96900 * b_[2] + w * 0.1538520;
        b_[3] = 0.86650 * b_[3] + w * 0.3104856;
        b_[4] = 0.55000 * b_[4] + w * 0.5329522;
        b_[5] = -0.7616 * b_[5] - w * 0.0168980;
        const double p = b_[0] + b_[1] + b_[2] + b_[3] + b_[4] + b_[5] + b_[6] + w * 0.5362;
        b_[6] = w * 0.115926;
        return p * 0.1;
    }

private:
    Rng rng_;
    double b_[7] = {0, 0, 0, 0, 0, 0, 0};
};

// RBJ constant-peak-gain band-pass (R. Bristow-Johnson, "Audio EQ
// Cookbook"): unity at fc.
class BandPass {
public:
    BandPass(double fc, double q, double rate) {
        const double w = 2.0 * kPi * fc / rate, alpha = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0_ = alpha / a0;
        b2_ = -alpha / a0;
        a1_ = -2.0 * std::cos(w) / a0;
        a2_ = (1.0 - alpha) / a0;
    }
    double next(double x) {
        const double y = b0_ * x + s1_;
        s1_ = -a1_ * y + s2_;
        s2_ = b2_ * x - a2_ * y;
        return y;
    }

private:
    double b0_, b2_, a1_, a2_, s1_ = 0.0, s2_ = 0.0;
};

struct Stereo {
    std::vector<float> l, r;
    explicit Stereo(std::size_t n = 0) : l(n), r(n) {}
};

// Feeds the core in blocks whose sizes come from next_block(); after each
// block, on_block(samples_done) may change parameters or read the gains.
inline void run(sonora::tonaltrim::TonalTrimCore& core, const Stereo& in, Stereo& out,
                const std::function<std::uint32_t()>& next_block,
                const std::function<void(std::size_t)>& on_block = {}) {
    const std::size_t n = in.l.size();
    out = Stereo(n);
    std::size_t done = 0;
    while (done < n) {
        const auto len = static_cast<std::uint32_t>(std::min<std::size_t>(next_block(), n - done));
        const float* i2[2] = {in.l.data() + done, in.r.data() + done};
        float* o2[2] = {out.l.data() + done, out.r.data() + done};
        core.process(i2, o2, len);
        done += len;
        if (on_block) on_block(done);
    }
}

inline std::function<std::uint32_t()> fixed(std::uint32_t n) {
    return [n] { return n; };
}

inline double db(double x) { return 20.0 * std::log10(std::max(x, 1e-300)); }

// The band whose centre is nearest hz.
inline std::uint32_t band_near(double hz) {
    const auto c = sonora::tonaltrim::band_centres();
    std::uint32_t best = 0;
    for (std::uint32_t b = 1; b < sonora::tonaltrim::kBands; ++b)
        if (std::fabs(std::log(c[b] / hz)) < std::fabs(std::log(c[best] / hz))) best = b;
    return best;
}

}  // namespace tt_test

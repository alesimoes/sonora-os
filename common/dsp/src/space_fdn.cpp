// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/space_fdn.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::dsp {

namespace {

constexpr std::uint32_t kLines = SpaceFdn::kLines, kHalf = SpaceFdn::kHalf;

// Which length of the geometric series each line takes: both halves get
// short and long ones, and their sums agree within a step of the series.
constexpr std::uint32_t kRank[kLines] = {0, 3, 4, 7, 8, 11, 12, 15, 1, 2, 5, 6, 9, 10, 13, 14};
// Row orders of the two Hadamard matrices, so no line feeds itself with the
// same sign pattern the other half uses.
constexpr std::uint32_t kRowA[kHalf] = {5, 6, 7, 0, 1, 2, 3, 4};
constexpr std::uint32_t kRowB[kHalf] = {3, 6, 1, 4, 7, 2, 5, 0};
// Injection and output signs of a half, orthogonal: the direct sound is the
// caller's to add, not a side effect of the network.
constexpr double kIn[kHalf] = {1, 1, -1, 1, -1, -1, 1, 1};
constexpr double kOut[kHalf] = {1, -1, 1, 1, -1, -1, -1, -1};
constexpr double kNorm = 0.35355339059327376;  // 1 / sqrt(8)

// The swing's rate per line, in Hz: apart enough that they never line up.
double swing_hz(std::uint32_t i) noexcept { return 0.55 + 0.07 * i; }

inline void hadamard8(double* v) noexcept {
    for (std::uint32_t h = 1; h < kHalf; h <<= 1) {
        for (std::uint32_t i = 0; i < kHalf; i += h << 1) {
            for (std::uint32_t j = i; j < i + h; ++j) {
                const double a = v[j], b = v[j + h];
                v[j] = a + b;
                v[j + h] = a - b;
            }
        }
    }
    for (std::uint32_t i = 0; i < kHalf; ++i) v[i] *= kNorm;
}

bool is_prime(std::uint32_t n) {
    if (n < 4) return n >= 2;
    if (n % 2 == 0) return false;
    for (std::uint32_t d = 3; d * d <= n; d += 2) {
        if (n % d == 0) return false;
    }
    return true;
}

}  // namespace

void SpaceFdn::lengths_for(double scale, double sample_rate, std::uint32_t* out) {
    std::uint32_t by_rank[kLines];
    for (std::uint32_t i = 0; i < kLines; ++i) {
        const double sec = kMinSeconds * std::pow(kMaxSeconds / kMinSeconds, i / (kLines - 1.0));
        const long want = std::lround(sec * scale * sample_rate);
        const auto usable = [&](long n) {
            if (n < 5 || !is_prime(static_cast<std::uint32_t>(n))) return false;
            for (std::uint32_t j = 0; j < i; ++j) {
                if (by_rank[j] == static_cast<std::uint32_t>(n)) return false;
            }
            return true;
        };
        long d = 0;
        while (!usable(want - d) && !usable(want + d)) ++d;
        by_rank[i] = static_cast<std::uint32_t>(usable(want - d) ? want - d : want + d);
    }
    for (std::uint32_t i = 0; i < kLines; ++i) out[i] = by_rank[kRank[i]];
}

void SpaceFdn::prepare(double sample_rate, std::uint32_t max_length) {
    fs_ = sample_rate;
    const std::uint32_t need = max_length + static_cast<std::uint32_t>(std::ceil(kMaxSwingSeconds * sample_rate)) + 4;
    std::uint32_t size = 1;
    while (size < need) size <<= 1;
    mask_ = size - 1;
    for (std::uint32_t i = 0; i < kLines; ++i) {
        buf_[i].assign(size, 0.0f);
        cur_[i] = old_[i] = 5;
        gain_[i] = gain_tgt_[i] = 1.0;
        gain_inc_[i] = 0.0;
    }
    fade_pos_ = fade_len_ = 0;
    gain_left_ = 0;
    reset();
}

void SpaceFdn::reset() noexcept {
    age_ = 0;
    pos_ = 0;
    for (std::uint32_t i = 0; i < kLines; ++i) {
        low_[i].reset();
        high_[i].reset();
        old_[i] = cur_[i];
        phase_[i] = 0.381966 * i - std::floor(0.381966 * i);  // the golden angle: spread, never equal
        off_[i] = off_inc_[i] = 0.0;
    }
    fade_pos_ = fade_len_;
    ctl_left_ = 0;
}

void SpaceFdn::set_coupling(double s) noexcept {
    s_ = clamp(s, 0.0, 1.0);
    c_ = std::sqrt(1.0 - s_ * s_);
}

void SpaceFdn::set_swing(double seconds) noexcept { swing_ = clamp(seconds, 0.0, kMaxSwingSeconds) * fs_; }

void SpaceFdn::set_lengths(const std::uint32_t* lengths, std::uint32_t fade_samples, bool jump) noexcept {
    const bool now = jump || fade_samples == 0;
    if (!now && fading()) return;
    const auto swing = static_cast<std::uint32_t>(std::ceil(kMaxSwingSeconds * fs_));
    const std::uint32_t cap = mask_ - swing - 3;
    for (std::uint32_t i = 0; i < kLines; ++i) {
        const std::uint32_t to = clamp(lengths[i], 5u, cap);
        old_[i] = now ? to : cur_[i];
        cur_[i] = to;
    }
    fade_len_ = now ? 0 : fade_samples;
    fade_pos_ = 0;
}

void SpaceFdn::set_decay(const DecaySpec& spec, std::uint32_t ramp) noexcept {
    for (std::uint32_t i = 0; i < kLines; ++i) {
        const LineFilter f = design_line(spec, fs_, static_cast<double>(cur_[i]));
        gain_tgt_[i] = f.gain;
        if (ramp == 0) {
            low_ramp_[i].set(to_svf(f.low));
            high_ramp_[i].set(to_svf(f.high));
            gain_[i] = f.gain;
        } else {
            low_ramp_[i].ramp_to(to_svf(f.low), ramp);
            high_ramp_[i].ramp_to(to_svf(f.high), ramp);
            gain_inc_[i] = (f.gain - gain_[i]) / static_cast<double>(ramp);
        }
    }
    gain_left_ = ramp;
}

double SpaceFdn::state_energy() const noexcept {
    double e = 0.0;
    for (std::uint32_t i = 0; i < kLines; ++i) {
        const std::uint32_t reach = cur_[i] > old_[i] ? cur_[i] : old_[i];
        for (std::uint32_t k = 0; k < reach; ++k) {
            const double x = at(i, k);
            e += x * x;
        }
    }
    return e;
}

// Third-order Lagrange around `back` samples (1 or more) behind the last
// one written. On a whole number of samples it is that sample, exactly.
double SpaceFdn::read(std::uint32_t line, double back) const noexcept {
    const double fl = std::floor(back);
    const auto base = static_cast<std::uint32_t>(fl) - 1u;
    const double d = back - fl + 1.0;
    const double d1 = d - 1.0, d2 = d - 2.0, d3 = d - 3.0;
    return -d1 * d2 * d3 / 6.0 * at(line, base) + d * d2 * d3 / 2.0 * at(line, base + 1) -
           d * d1 * d3 / 2.0 * at(line, base + 2) + d * d1 * d2 / 6.0 * at(line, base + 3);
}

// The swing is a line between points kControl samples apart. A line that
// ends on zero is set there, so a frozen network reads whole samples.
void SpaceFdn::step_swing(double freeze) noexcept {
    const double depth = swing_ * (1.0 - freeze);
    for (std::uint32_t i = 0; i < kLines; ++i) {
        if (depth == 0.0 && off_inc_[i] == 0.0) {
            off_[i] = 0.0;
            continue;
        }
        phase_[i] += swing_hz(i) * kControl / fs_;
        phase_[i] -= std::floor(phase_[i]);
        const double to = depth == 0.0 ? 0.0 : depth * std::sin(kTwoPi * phase_[i]);
        off_inc_[i] = (to - off_[i]) / kControl;
        // Rounding leaves the end of a line to nothing a hair off nothing.
        if (depth == 0.0 && std::fabs(off_[i]) < 1e-9) off_[i] = off_inc_[i] = 0.0;
    }
    ctl_left_ = kControl;
}

void SpaceFdn::tick(double in_l, double in_r, double freeze, double& out_l, double& out_r) noexcept {
    if (ctl_left_ == 0) step_swing(freeze);
    --ctl_left_;
    // Every line is read before any is written; the push comes after, so a
    // delay of m is m - 1 back.
    double v[kLines];
    if (fading()) {
        const double w = 0.5 - 0.5 * std::cos(kPi * (static_cast<double>(fade_pos_) / fade_len_));
        for (std::uint32_t i = 0; i < kLines; ++i) {
            v[i] = (1.0 - w) * read(i, old_[i] - 1.0 + off_[i]) + w * read(i, cur_[i] - 1.0 + off_[i]);
        }
        ++fade_pos_;
    } else {
        for (std::uint32_t i = 0; i < kLines; ++i) v[i] = read(i, cur_[i] - 1.0 + off_[i]);
    }
    for (std::uint32_t i = 0; i < kLines; ++i) off_[i] += off_inc_[i];

    if (gain_left_ != 0) {
        --gain_left_;
        for (std::uint32_t i = 0; i < kLines; ++i) {
            gain_[i] = gain_left_ == 0 ? gain_tgt_[i] : gain_[i] + gain_inc_[i];
        }
    }
    const double keep = 1.0 - freeze;
    for (std::uint32_t i = 0; i < kLines; ++i) {
        // The shelves run through a freeze, so leaving it starts from a
        // settled filter.
        const double a = gain_[i] * high_[i].tick(high_ramp_[i].next(), low_[i].tick(low_ramp_[i].next(), v[i]));
        v[i] = freeze == 0.0 ? a : (freeze == 1.0 ? v[i] : keep * a + freeze * v[i]);
    }

    double* const a = v;
    double* const b = v + kHalf;
    hadamard8(a);
    hadamard8(b);
    pos_ = (pos_ + 1) & mask_;
    if (age_ <= mask_) ++age_;
    double yl = 0.0, yr = 0.0;
    const double xl = kNorm * keep * in_l, xr = kNorm * keep * in_r;
    for (std::uint32_t i = 0; i < kHalf; ++i) {
        const double p = a[kRowA[i]], q = b[kRowB[i]];
        const double l = c_ * p + s_ * q + kIn[i] * xl;
        const double r = s_ * p - c_ * q + kIn[i] * xr;
        buf_[i][pos_] = static_cast<float>(l);
        buf_[kHalf + i][pos_] = static_cast<float>(r);
        yl += kOut[i] * l;
        yr += kOut[i] * r;
    }
    out_l = kNorm * yl;
    out_r = kNorm * yr;
}

}  // namespace sonora::dsp

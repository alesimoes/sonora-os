// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pluck/pluck_string.h"

#include <algorithm>
#include <cmath>

#include "sonora/pluck/pluck_tuning.h"

namespace sonora::pluck {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDcHz = 20.0;

double lerp(double a, double b, double t) { return a + (b - a) * t; }

bool positive(double v) { return std::isfinite(v) && v > 0.0; }

// One period of noise, through the comb a pick at `position` of the string
// makes (the partials with a node there are missing) and a one-pole low-pass
// in Hz, peak-normalised to `gain`.
std::vector<double> make_burst(double period, double position, double cutoff_hz, double rate, double gain,
                               std::uint64_t seed) {
    const std::size_t n = std::max<std::size_t>(2, static_cast<std::size_t>(std::lround(period)));
    std::vector<double> noise(n);
    std::uint64_t state = seed;
    for (double& v : noise) v = burst_noise(state);
    const std::size_t d = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(position * period)));
    std::vector<double> out(n);
    const double a = std::exp(-2.0 * kPi * cutoff_hz / rate);
    double lp = 0.0, peak = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double comb = noise[i] - (i >= d ? noise[i - d] : 0.0);
        lp = (1.0 - a) * comb + a * lp;
        out[i] = lp;
        peak = std::max(peak, std::fabs(lp));
    }
    if (peak > 0.0)
        for (double& v : out) v *= gain / peak;
    return out;
}

}  // namespace

double burst_noise(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

bool PluckString::start(const StringSpec& spec, double rate, std::uint64_t seed) {
    LoopTuning t;
    if (!positive(spec.t60_s) || !positive(spec.gain) || !std::isfinite(spec.brightness) ||
        !solve_tuning(spec.hz, rate, t))
        return false;
    spec_ = spec;
    spec_.brightness = std::clamp(spec.brightness, 0.0, 1.0);
    rate_ = rate;
    m_ = t.m;
    ap_a_ = t.allpass_a;
    ap_x1_ = ap_y1_ = dc_x1_ = dc_y1_ = 0.0;
    line_.assign(m_ + 3, 0.0);
    pos_ = 0;
    const double bright = spec_.brightness;
    b_ = solve_loss(spec.hz, rate, spec.t60_s, spec.t60_s * lerp(kDarkRingRatio, kBrightRingRatio, bright));
    set_decay(spec.t60_s);
    dc_r_ = std::exp(-2.0 * kPi * kDcHz / rate);
    // Picked at the middle (0.5) the even partials vanish; at 0.08 almost none do.
    burst_ = make_burst(rate / spec.hz, lerp(0.5, 0.08, bright), lerp(1500.0, 9000.0, bright), rate, spec.gain,
                        seed);
    burst_pos_ = 0;
    return true;
}

void PluckString::set_decay(double t60_s) { g_ = solve_gain(spec_.hz, rate_, b_, t60_s); }

void PluckString::damp(double t60_s) {
    if (positive(t60_s)) set_decay(t60_s);
}

double PluckString::tick() {
    const double e = burst_pos_ < burst_.size() ? burst_[burst_pos_++] : 0.0;
    const std::size_t s = line_.size();
    const double z0 = line_[(pos_ + s - m_) % s];
    const double z1 = line_[(pos_ + s - m_ - 1) % s];
    const double z2 = line_[(pos_ + s - m_ - 2) % s];
    const double l = b_ * z0 + (1.0 - 2.0 * b_) * z1 + b_ * z2;
    const double ap = ap_a_ * l + ap_x1_ - ap_a_ * ap_y1_;
    ap_x1_ = l;
    ap_y1_ = ap;
    const double y = e + g_ * ap;
    line_[pos_] = y;
    pos_ = (pos_ + 1) % s;
    const double out = y - dc_x1_ + dc_r_ * dc_y1_;
    dc_x1_ = y;
    dc_y1_ = out;
    return out;
}

}  // namespace sonora::pluck

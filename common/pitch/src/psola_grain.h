// SPDX-License-Identifier: GPL-3.0-or-later
//
// Private to psola_render.cpp (ADR-0360 section 4): what one grain needs.
//   - Curve: a RenderCurves vector read at any sample, and the test for
//     "exactly 1 over this stretch" that identity rests on.
//   - SincReader: the input read between samples, band-limited. A synthesis
//     mark falls between samples; rounding it would jitter every grain by up
//     to half a sample, which is phase noise on the upper harmonics.
//   - refine_marks: the marks are whole samples, so two neighbouring grains
//     can sit up to a sample apart on the waveform. The lag that best lines
//     up one cycle with the next (normalised cross-correlation, parabolic
//     peak) gives each mark its place to a fraction of a sample.
//   - Grain: one windowed cycle pair on its way to the output.
// Offline: allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/pitch/marks.h"

namespace sonora::pitch::psola {

constexpr double kPi = 3.14159265358979323846;

class Curve {
public:
    Curve(const std::vector<float>& values, std::size_t hop) : v_(values), hop_(double(hop)) {}

    // Linear between frames; past the last frame the curve holds.
    double at(double sample) const {
        const double pos = std::max(0.0, sample) / hop_;
        const std::size_t i = std::min(std::size_t(pos), v_.size() - 1);
        const std::size_t j = std::min(i + 1, v_.size() - 1);
        const double a = double(v_[i]), b = double(v_[j]);
        return a + (b - a) * (pos - double(i));
    }

    // True when the curve is exactly 1 on the whole of [from, to].
    bool unit(double from, double to) const {
        const std::size_t last = v_.size() - 1;
        const std::size_t i0 = std::min(std::size_t(std::max(0.0, from) / hop_), last);
        const std::size_t i1 = std::min(std::size_t(std::ceil(std::max(0.0, to) / hop_)), last);
        for (std::size_t i = i0; i <= i1; ++i) {
            if (v_[i] != 1.0f) return false;
        }
        return true;
    }

private:
    const std::vector<float>& v_;
    double hop_;
};

// A Kaiser-windowed sinc (beta 9: stop band near -90 dB), 12 zero crossings a
// side, tabulated at 512 points a crossing and read linearly.
class SincReader {
public:
    static constexpr int kZeros = 12;
    static constexpr int kTaps = 2 * kZeros;

    SincReader() : table_(std::size_t(kZeros * kOver + 2), 0.0f) {
        const double beta = 9.0;
        const double norm = bessel_i0(beta);
        for (int i = 0; i <= kZeros * kOver; ++i) {
            const double u = double(i) / kOver;
            const double r = u / kZeros;
            const double window = bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / norm;
            const double sinc = i == 0 ? 1.0 : std::sin(kPi * u) / (kPi * u);
            table_[std::size_t(i)] = float(sinc * window);
        }
        table_[std::size_t(kZeros * kOver)] = 0.0f;
    }

    // The kernel at `u` input samples from its centre, for cutoff 1.
    double kernel(double u) const {
        const double a = std::fabs(u) * kOver;
        if (a >= double(kZeros * kOver)) return 0.0;
        const std::size_t i = std::size_t(a);
        const double f = a - double(i);
        return double(table_[i]) * (1.0 - f) + double(table_[i + 1]) * f;
    }

    // The taps that read `fraction` (0..1) of a sample past a whole one:
    // tap i weighs sample (whole - kZeros + 1 + i). They sum to 1.
    void taps(double fraction, float out[kTaps]) const {
        double sum = 0.0;
        double h[kTaps];
        for (int i = 0; i < kTaps; ++i) {
            h[i] = kernel(double(i - kZeros + 1) - fraction);
            sum += h[i];
        }
        for (int i = 0; i < kTaps; ++i) out[i] = float(h[i] / sum);
    }

private:
    static constexpr int kOver = 512;

    static double bessel_i0(double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    std::vector<float> table_;
};

// How far (in samples, fractional) the cycle at `b` sits from where a whole
// lag b - a puts it, by the cross-correlation of the two cycles at lags
// -2 .. 2 around it. 0 when the cycles do not reach or are silent.
inline double cycle_lag_residual(const std::vector<float>& x, std::size_t a, std::size_t b) {
    constexpr long kReach = 2;
    const long half = long(b - a) / 2;
    if (long(a) < half || b + std::size_t(half + kReach) >= x.size()) return 0.0;
    double c[2 * kReach + 1];
    for (long lag = -kReach; lag <= kReach; ++lag) {
        double num = 0.0, den = 0.0;
        for (long n = -half; n <= half; ++n) {
            const double u = double(x[std::size_t(long(a) + n)]);
            const double v = double(x[std::size_t(long(b) + lag + n)]);
            num += u * v;
            den += v * v;
        }
        c[lag + kReach] = den > 1e-18 ? num / std::sqrt(den) : 0.0;
    }
    long best = 0;
    for (long lag = -kReach; lag <= kReach; ++lag) {
        if (c[lag + kReach] > c[best + kReach]) best = lag;
    }
    if (!(c[best + kReach] > 0.0)) return 0.0;
    if (best == -kReach || best == kReach) return double(best);
    const double l = c[best + kReach - 1], m = c[best + kReach], r = c[best + kReach + 1];
    const double curve = l - 2.0 * m + r;
    return double(best) + (curve < 0.0 ? 0.5 * (l - r) / curve : 0.0);
}

// The marks as fractional samples: within a voiced run each mark is moved by
// the running sum of the lag residuals, with a leak (0.9 a cycle) and a bound
// so the marks stay the ones that were found. Unvoiced marks are not moved.
inline std::vector<double> refine_marks(const std::vector<float>& mono, const PitchMarks& marks,
                                        double max_period) {
    constexpr double kLeak = 0.9;
    constexpr double kBound = 4.0;
    constexpr std::size_t kShortest = 16;
    std::vector<double> at(marks.positions.size());
    double offset = 0.0;
    for (std::size_t k = 0; k < at.size(); ++k) {
        const bool chained = k > 0 && marks.voiced[k] && marks.voiced[k - 1] &&
                             double(marks.positions[k] - marks.positions[k - 1]) <= max_period &&
                             marks.positions[k] - marks.positions[k - 1] >= kShortest;
        if (!chained) {
            offset = 0.0;
        } else {
            const double residual = cycle_lag_residual(mono, marks.positions[k - 1], marks.positions[k]);
            offset = std::min(std::max(kLeak * offset + residual, -kBound), kBound);
        }
        at[k] = double(marks.positions[k]) + offset;
    }
    return at;
}

struct Grain {
    double centre = 0.0;  // output sample, fractional
    double source = 0.0;  // the analysis mark it is read around
    double left = 0.0;    // window half-widths in output samples
    double right = 0.0;
    double formant = 1.0;
    double amp = 1.0;
    // Locked on its own analysis mark with nothing to change: the input itself.
    bool plain = false;

    // Hann halves, 1 at the centre, 0 at centre - left and centre + right.
    double window(double sample) const {
        const double d = sample - centre;
        const double width = d < 0.0 ? left : right;
        const double r = std::fabs(d);
        if (r >= width) return r == 0.0 ? 1.0 : 0.0;
        return 0.5 + 0.5 * std::cos(kPi * r / width);
    }
};

}  // namespace sonora::pitch::psola

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ladder: four one-pole low-passes in series with their last output fed
// back, inverted, to the input. Trapezoidal (topology-preserving) integrators
// with the feedback loop solved in the same sample (V. Zavalishin, The Art of
// VA Filter Design, rev. 2.1.2, 2018, chapters 3 and 5), so the cutoff stays
// exact after prewarping and the self-oscillation lands on it. One saturator
// sits at the loop's summing point (S. D'Angelo and V. Valimaki, ICASSP 2013,
// put it in the transistor pair there); the implicit equation
//     u = tanh(v - k y4),  y4 = G^4 u + S
// is monotonic in u and solved by two Halley steps (a tanh gives its own second
// derivative away) from the linear answer.
//
// Stability is by construction, under any modulation: u is held to
// |u| <= 1, as the tanh is, and a stage's state obeys s' = (1 - 2G) s + 2G v, which keeps
// |s| <= max(1, g) for every G = g / (1 + g) a cutoff can give.
#pragma once

#include <cmath>

#include "sonora/rt.h"
#include "tanh_table.h"

namespace sonora::native::ladder {

inline constexpr double kPiValue = 3.14159265358979323846;
// Feedback gain at resonance 100 %; the linear loop oscillates at 4.
inline constexpr double kMaxFeedback = 4.5;

inline double feedback_of(double resonance_percent) noexcept { return kMaxFeedback * 0.01 * resonance_percent; }

// Half of the pass band the feedback takes away is given back at the input:
// the DC gain is (1 + k/2) / (1 + k), -4.4 dB at the edge of oscillation
// instead of -14 dB.
inline double makeup_of(double k) noexcept { return 1.0 + 0.5 * k; }

// The prewarped integrator gain at the oversampled rate.
inline double g_of(double cutoff_hz, double rate) noexcept {
    const double top = std::fmin(20000.0, 0.45 * rate);
    return std::tan(kPiValue * std::fmin(cutoff_hz, top) / rate);
}

// What the cutoff and the feedback fix for every tick at one host sample.
struct LadderGains {
    double G = 0.0, G2 = 0.0, G3 = 0.0, k = 0.0;
    double a = 0.0, linear = 1.0;  // k G^4 and 1 / (1 + k G^4)

    static LadderGains of(double cutoff_gain, double feedback) noexcept SONORA_RT {
        LadderGains g;
        g.G = cutoff_gain / (1.0 + cutoff_gain);
        g.G2 = g.G * g.G;
        g.G3 = g.G2 * g.G;
        g.k = feedback;
        g.a = feedback * g.G2 * g.G2;
        g.linear = 1.0 / (1.0 + g.a);
        return g;
    }
};

class Ladder {
public:
    void reset() noexcept SONORA_RT { s_[0] = s_[1] = s_[2] = s_[3] = 0.0; }

    // One sample at the oversampled rate. `v` is the driven input, `poles` 2 or 4 (which stage is heard; the loop always closes
    // round all four).
    double tick(const TanhTable& tanh, double v, const LadderGains& g, int poles) noexcept SONORA_RT {
        const double G = g.G, a = g.a;
        const double rest = (1.0 - G) * (g.G3 * s_[0] + g.G2 * s_[1] + G * s_[2] + s_[3]);
        const double c = v - g.k * rest;
        double u = clipped(c * g.linear);
        for (int i = 0; i < 2; ++i) {
            const double t = tanh(c - a * u);
            const double slope = 1.0 - t * t;
            // f = u - t, f' = 1 + a slope, f'' = 2 a^2 t slope
            const double f = u - t, d = 1.0 + a * slope;
            u -= f * d / (d * d - f * a * a * t * slope);
        }
        u = clipped(u);  // whatever the steps left
        double x = u, y2 = 0.0;
        for (int i = 0; i < 4; ++i) {
            const double d = G * (x - s_[i]);
            const double y = s_[i] + d;
            s_[i] = y + d;
            x = y;
            if (i == 1) y2 = y;
        }
        return poles == 2 ? y2 : x;
    }

private:
    static double clipped(double u) noexcept SONORA_RT { return u > 1.0 ? 1.0 : (u < -1.0 ? -1.0 : u); }

    double s_[4] = {0.0, 0.0, 0.0, 0.0};
};

}  // namespace sonora::native::ladder

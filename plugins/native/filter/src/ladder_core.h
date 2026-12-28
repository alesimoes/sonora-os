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
// is monotonic in u and solved by two Newton steps from the linear answer.
//
// Stability is by construction, under any modulation: u is a tanh, so
// |u| <= 1, and a stage's state obeys s' = (1 - 2G) s + 2G v, which keeps
// |s| <= max(1, g) for every G = g / (1 + g) a cutoff can give.
#pragma once

#include <cmath>

#include "sonora/rt.h"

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

class Ladder {
public:
    void reset() noexcept SONORA_RT { s_[0] = s_[1] = s_[2] = s_[3] = 0.0; }

    // One sample at the oversampled rate. `G` = g / (1 + g), `v` the driven
    // input, `poles` 2 or 4 (which stage is heard; the loop always closes
    // round all four).
    double tick(double v, double G, double k, int poles) noexcept SONORA_RT {
        const double G2 = G * G, G4 = G2 * G2;
        const double rest = (1.0 - G) * (G2 * G * s_[0] + G2 * s_[1] + G * s_[2] + s_[3]);
        const double c = v - k * rest;
        const double a = k * G4;
        double u = c / (1.0 + a);
        u = u > 1.0 ? 1.0 : (u < -1.0 ? -1.0 : u);
        for (int i = 0; i < 2; ++i) {
            const double t = std::tanh(c - a * u);
            u -= (u - t) / (1.0 + a * (1.0 - t * t));
        }
        u = std::tanh(c - a * u);  // whatever Newton left, |u| <= 1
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
    double s_[4] = {0.0, 0.0, 0.0, 0.0};
};

}  // namespace sonora::native::ladder

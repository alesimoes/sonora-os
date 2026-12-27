// SPDX-License-Identifier: GPL-3.0-or-later
//
// The passive treble / middle / bass network of a guitar amplifier
// (ADR-0392), after D. T. Yeh and J. O. Smith's paper on discretising the
// classic tone stack, DAFx-06, Montreal, 2006, figure 1:
//
//   u --Ctreble-- a --[ Rtreble ]-- c      out = the treble pot's wiper
//   u --Rslope--- b --Cbass--- c --[ Rbass ]-- e --[ Rmid ]-- ground
//                 b --Cmid---- the middle pot's wiper
//
// The three controls load each other, which is the point: three independent
// EQ bands are not this circuit, and there is a dip in the middle even with
// Middle at the top. As in the paper the source is ideal and the output is
// not loaded.
//
// Two forms:
// - tone_stack_response(): the paper's third-order transfer function, for
//   tests and drawing.
// - ToneStack: the audio path, the same circuit in mesh form. With i1, i2,
//   i3 the currents of Ctreble, Cbass and Cmid, the capacitor voltages are
//   v = u - R i with a symmetric, purely resistive R and no division by a
//   pot's resistance, so both ends of every pot are ordinary values. Each
//   capacitor is a trapezoidal companion (i = g v - s, g = 2 C fs). The
//   state is the capacitors' own, so turning a control moves the resistors
//   under charged capacitors, as in the amplifier, and does not click as the
//   coefficients of a direct-form filter would.
//
// The trapezoidal rule is the bilinear transform: run it oversampled (the
// amplifier does, at 176 kHz or more), where the warping under 20 kHz is
// small.
#pragma once

#include <complex>

#include "sonora/rt.h"

namespace sonora::dsp {

// Ohms and farads. Defaults: the paper's figure 1.
struct ToneStackCircuit {
    double r_treble = 250e3;
    double r_bass = 1e6;
    double r_mid = 25e3;
    double r_slope = 56e3;
    double c_treble = 250e-12;
    double c_bass = 20e-9;
    double c_mid = 20e-9;
};

// Controls are the pots' electrical positions, 0 to 1 (a taper is the
// caller's: tone_stack_log_taper for Bass).
std::complex<double> tone_stack_response(const ToneStackCircuit& c, double treble, double bass, double mid,
                                         double f_hz) noexcept;

// A logarithmic pot's resistance for its rotation, 0 to 1: about 0.09 at noon.
double tone_stack_log_taper(double rotation) noexcept SONORA_RT;

class ToneStack {
public:
    // Not real-time by contract only: it allocates nothing. Clears the state;
    // set() must follow.
    void prepare(double sample_rate, const ToneStackCircuit& circuit) noexcept;
    // Solves the resistive network for new positions: a 3 x 3 inverse, no
    // allocation. Call it at control rate, not per sample.
    void set(double treble, double bass, double mid) noexcept SONORA_RT;
    void reset() noexcept SONORA_RT { s_[0] = s_[1] = s_[2] = 0.0; }

    double tick(double u) noexcept SONORA_RT {
        double i[3];
        double next[3];
        for (int k = 0; k < 3; ++k) {
            const double v = n_[k] * u + k_[k][0] * s_[0] + k_[k][1] * s_[1] + k_[k][2] * s_[2];
            const double gv = g_[k] * v;
            i[k] = gv - s_[k];
            next[k] = gv + i[k];
        }
        for (int k = 0; k < 3; ++k) s_[k] = next[k];
        // The wiper of the treble pot: node c, and the treble pot's share.
        return (lower_ + upper_) * (i[0] + i[1]) + lower_ * i[2] + wiper_ * i[0];
    }

private:
    ToneStackCircuit c_;
    double g_[3] = {};      // the companions' conductances, 2 C fs
    double s_[3] = {};      // their history currents
    double n_[3] = {};      // v = n u + K s
    double k_[3][3] = {};
    double lower_ = 0.0;    // the middle pot below its wiper
    double upper_ = 0.0;    // the bass pot in use, and the middle pot above the wiper
    double wiper_ = 0.0;    // the treble pot between node c and its wiper
};

}  // namespace sonora::dsp

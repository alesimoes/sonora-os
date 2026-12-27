// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS Echo's Clean and Tape characters add to the feedback loop
// (delay.h). Header-only, fixed state, nothing allocated: every function
// here runs in process().
//
// - LoopLimiter: a gain, never a waveshaper, so it makes no harmonics to
//   alias. The loop may hold the louder of 0 dBFS and the input's own peak;
//   past that the gain comes down in 5 ms and recovers over 200 ms. At once
//   would put a kink in every cycle of a low note (residue above 5 kHz at
//   -52 dBFS for a 100 Hz tone, against -100 with 5 ms), and the loop needs
//   no hard wall: its gain is under 1, so it grows over many repeats. Dense
//   noise at 95 % then peaks 2 dB over the ceiling. One gain for both
//   channels, so the image does not move. A loop that never met the ceiling
//   has a gain of exactly 1 and is linear.
// - TapeSaturation: tanh(d x) / d, unity gain for a small signal, by
//   first-order antiderivative anti-aliasing (J. D. Parker, V. Zavalishin,
//   E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using
//   continuous-time convolution", DAFx-16, 2016, equation 11). F(u) =
//   ln cosh u in closed form. The half sample it delays by is far under the
//   wow; its droop above 10 kHz is part of a tape's loss.
// - TapeWear: one knob, 0 to 1, for what a worn machine does on each pass:
//   drive, the playback head's treble loss, wow and flutter. The figures
//   are design choices inside the range of a consumer echo unit, not a
//   model of one machine.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/lfo.h"
#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::native::echo {

class LoopLimiter {
public:
    static constexpr double kReleaseSeconds = 0.200, kGainSeconds = 0.005;
    void prepare(double fs) noexcept {
        step_ = 1.0 - std::exp(-1.0 / (kGainSeconds * fs));
        keep_ = std::exp(-1.0 / (kReleaseSeconds * fs));
        reset();
    }
    void reset() noexcept {
        in_ = loop_ = 0.0;
        gain_ = 1.0;
    }
    // `input` and `loop`: the largest magnitudes over the channels, of the
    // input and of what is about to be written. The gain for the write.
    double gain(double input, double loop) noexcept SONORA_RT {
        in_ = std::fmax(input, keep_ * in_);
        loop_ = std::fmax(loop, keep_ * loop_);
        const double ceiling = std::fmax(1.0, in_);
        gain_ += step_ * ((loop_ > ceiling ? ceiling / loop_ : 1.0) - gain_);
        return gain_;
    }

private:
    double keep_ = 0.0, step_ = 1.0, in_ = 0.0, loop_ = 0.0, gain_ = 1.0;
};

class TapeSaturation {
public:
    void reset() noexcept { u1_ = F1_ = 0.0; }
    double tick(double x, double drive) noexcept SONORA_RT {
        const double u = drive * x;
        const double F = log_cosh(u);
        const double du = u - u1_;
        // Too small a step for the quotient: the curve at its midpoint.
        const double y = std::fabs(du) < 1e-5 ? std::tanh(0.5 * (u + u1_)) : (F - F1_) / du;
        u1_ = u;
        F1_ = F;
        return y / drive;
    }

private:
    // ln cosh u without overflow: |u| + ln(1 + e^(-2|u|)) - ln 2.
    static double log_cosh(double u) noexcept {
        const double a = std::fabs(u);
        return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
    }
    double u1_ = 0.0, F1_ = 0.0;
};

struct TapeWear {
    static double drive(double wear) noexcept { return 1.0 + 1.5 * wear; }
    // The treble loss of one pass: 14 kHz new, 3.5 kHz worn, 6 dB/octave.
    static double loss_hz(double wear) noexcept { return 14000.0 * std::pow(0.25, wear); }
};

// Wow and flutter as a swing of the read point, in seconds: the integral of
// the speed error, so a peak speed error e at f Hz is e / (2 pi f).
class TapeMotion {
public:
    static constexpr double kWowHz = 0.7, kFlutterHz = 6.3;
    static constexpr double kWowPeak = 0.004, kFlutterPeak = 0.0012;  // speed error at full wear
    static constexpr double kMaxSwingSeconds =
        kWowPeak / (dsp::kTwoPi * kWowHz) + kFlutterPeak / (dsp::kTwoPi * kFlutterHz);
    void prepare(double fs) noexcept {
        wow_.set_rate(kWowHz, fs);
        flutter_.set_rate(kFlutterHz, fs);
        reset();
    }
    void reset() noexcept {
        wow_.reset(0.0);
        flutter_.reset(0.0);
    }
    // The swing `samples` on from the last call: slow enough (6.3 Hz) to be
    // read once per control block and joined by a line.
    double step(double wear, std::uint32_t samples) noexcept SONORA_RT {
        for (std::uint32_t i = 0; i < samples; ++i) {
            wow_.advance();
            flutter_.advance();
        }
        const double s = kWowPeak / (dsp::kTwoPi * kWowHz) * wow_.value(dsp::LfoShape::Sine) +
                         kFlutterPeak / (dsp::kTwoPi * kFlutterHz) * flutter_.value(dsp::LfoShape::Sine);
        return wear * s;
    }

private:
    dsp::Lfo wow_, flutter_;
};

}  // namespace sonora::native::echo

// SPDX-License-Identifier: GPL-3.0-or-later
//
// One plucked string, extended Karplus-Strong (Jaffe and Smith, "Extensions
// of the Karplus-Strong plucked-string algorithm", CMJ 7(2), 1983):
//
//   y[n] = e[n] + g * A(L(y[n - M]))
//
// e: a one-period noise burst through a pick-position comb; L: a symmetric
// three-tap loss filter, linear phase, exactly one sample of delay; A: a
// first-order Thiran all-pass taking the fractional rest of the period.
// The all-pass coefficient is solved for its phase delay AT the fundamental,
// so the pitch is exact at every rate, and g and L are solved from decay
// times in seconds at the fundamental and at a fixed frequency in Hz, so the
// same StringSpec sounds alike at 44.1, 48 and 96 kHz.
//
// Deterministic: the burst comes from a fixed generator seeded by `seed`.
// Offline: start() allocates; tick() and damp() do not, but nothing here is
// meant for an audio callback.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sonora::pluck {

struct StringSpec {
    double hz = 110.0;          // fundamental; the rate must give a period of 3 samples or more
    double t60_s = 2.0;         // decay to -60 dB of the fundamental
    double brightness = 0.5;    // 0 dark .. 1 bright: pick near the middle .. near the bridge,
                                // and how long the upper partials ring
    double gain = 0.3;          // the burst's peak
};

// The decay of the partial at kBrightRefHz relative to the fundamental's,
// at brightness 0 and 1 (a fraction of t60_s).
inline constexpr double kBrightRefHz = 2500.0;
inline constexpr double kDarkRingRatio = 0.08;
inline constexpr double kBrightRingRatio = 0.4;

class PluckString {
public:
    // False when the rate cannot hold the period (hz too high) or a value is
    // not finite and positive.
    bool start(const StringSpec& spec, double rate, std::uint64_t seed);
    double tick();
    // From now on the fundamental decays to -60 dB in `t60_s` (a hand on the
    // string at the note's end); the partials keep their ratio.
    void damp(double t60_s);
    double rate() const { return rate_; }
    double hz() const { return spec_.hz; }

private:
    void set_decay(double t60_s);

    StringSpec spec_;
    double rate_ = 48000.0;
    std::vector<double> line_;     // y history, M + 3
    std::size_t pos_ = 0;
    std::vector<double> burst_;
    std::size_t burst_pos_ = 0;
    double b_ = 0.0;               // loss filter side taps
    double g_ = 0.0;               // loop gain
    double ap_a_ = 0.0, ap_x1_ = 0.0, ap_y1_ = 0.0;
    double dc_x1_ = 0.0, dc_y1_ = 0.0, dc_r_ = 0.0;
    std::size_t m_ = 0;
};

// Fixed generator for the burst (splitmix64): the same seed gives the same
// numbers on every platform.
double burst_noise(std::uint64_t& state);

}  // namespace sonora::pluck

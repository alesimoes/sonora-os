// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop's tuning and loss solved from Hz and seconds (pluck_string.h).
// Pure functions, exposed for the tests.
#pragma once

#include <cstddef>

namespace sonora::pluck {

struct LoopTuning {
    std::size_t m = 0;     // whole samples of the delay line
    double allpass_a = 0;  // Thiran coefficient
    double delay = 0;      // the all-pass's phase delay at the fundamental, samples
};

// rate / hz = m + 1 (loss filter) + the all-pass's phase delay at hz. False
// when the period is under 3 samples.
bool solve_tuning(double hz, double rate, LoopTuning& out);

// Magnitude at `hz` of the loss filter [b, 1 - 2b, b].
double loss_magnitude(double b, double hz, double rate);
// The side tap b in [0, 0.25] that makes the partial at kBrightRefHz decay
// with t60 `ref_t60_s` while the fundamental decays with `t60_s`.
double solve_loss(double hz, double rate, double t60_s, double ref_t60_s);
// The loop gain that gives the fundamental a decay of `t60_s`.
double solve_gain(double hz, double rate, double b, double t60_s);

// Phase delay in samples of the first-order all-pass (a + z^-1) / (1 + a z^-1) at `hz`.
double allpass_delay(double a, double hz, double rate);

}  // namespace sonora::pluck

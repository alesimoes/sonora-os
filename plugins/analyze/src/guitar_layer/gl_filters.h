// SPDX-License-Identifier: GPL-3.0-or-later
//
// The few offline filters AS Guitar Layer needs (RBJ "Audio EQ Cookbook"
// biquads, transposed direct form II, in double): the low-pass ahead of the
// pitch tracker and the layer's low-cut, presence, air and fizz shaping.
// Every corner in Hz, so a setting means the same at every rate.
#pragma once

#include <vector>

namespace sonora::analyze::guitar_layer {

struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    double run(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

Biquad lowpass(double hz, double q, double rate);
Biquad highpass(double hz, double q, double rate);
Biquad peaking(double hz, double q, double db, double rate);
Biquad high_shelf(double hz, double db, double rate);

// Runs `x` through each filter in turn, from a cleared state.
void filter_in_place(std::vector<float>& x, std::vector<Biquad> chain);

}  // namespace sonora::analyze::guitar_layer

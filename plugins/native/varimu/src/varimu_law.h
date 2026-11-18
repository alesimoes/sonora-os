// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vari-Mu's static law, shared by process() (varimu.cpp) and the
// analytic response (varimu_response.cpp), so the graph and the sound read
// the same constants.
#pragma once

#include <cmath>

namespace sonora::native {
namespace {

// The cell: gain = (1 - u)^1.5, the three-halves law of the remote-cutoff
// tube's transconductance. The bias u rises with the rectified level as
// u = kUCeiling z / (1 + z), z = rho level / threshold: the bias network
// saturates (the grid draws current as it nears cutoff), which keeps the
// output rising with the input, and the cell's reduction approaches 40 dB
// (the ceiling, (1 - u)^1.5 = 0.01) without a corner. rho puts 2 dB of
// reduction at the threshold: u = 1 - 10^(-2/30).
constexpr double kUThreshold = 0.14228643;
constexpr double kUCeiling = 0.95360;
constexpr double kRho = kUThreshold / (kUCeiling - kUThreshold);

// Cell curvature: a gentle cubic and an even term that grows with the
// reduction (the stage works nearer cutoff, where its curve bends more).
// Generic values of ours; degree 3, so at 2x nothing it makes folds back.
constexpr double kK3 = 0.01;
constexpr double kK2Rest = 0.004;
constexpr double kK2Reduction = 0.03;
// Where the grid's swing is bounded, full scale = 1 (+14 dBFS): the cubic
// above is monotonic up to sqrt(1 / (3 kK3)) = 5.8.
constexpr double kCellRail = 5.0;

// The gain of the cell for a steady rectified key of linear amplitude
// `level`, with the threshold `thr` as a linear amplitude: the bias
// network, then the three-halves law.
inline double varimu_cell_gain(double level, double thr) noexcept {
    const double z = level * kRho / thr;
    const double v = 1.0 - kUCeiling * z / (1.0 + z);
    return v * std::sqrt(v);
}

// The amplitude out of the cell for a square wave of amplitude `a` at gain
// `g`: the grid's swing bound, then the cubic. The even term moves only the
// mean, which the output coupling capacitor removes, so for a square the
// amplitude is (f(+a) - f(-a)) / 2 exactly.
inline double varimu_cell_amplitude(double a, double g) noexcept {
    const double raw = a / kCellRail;
    const double x = a / std::sqrt(std::sqrt(1.0 + raw * raw * raw * raw));
    return g * (x - kK3 * x * x * x);
}

}  // namespace
}  // namespace sonora::native

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the feedback of a loop round a CircuitCell goes next (solve_loop()).
#include <algorithm>
#include <cmath>

#include "circuit_cell_impl.h"

namespace sonora::dsp {

namespace {

// The longest a stretched step of the feedback goes.
constexpr double kLongStepV = 50.0;

}  // namespace

namespace circuit_detail {

// The step from f, whose line asks for `want`. The line's own, unless the search
// has seen what it leads to: feedback being negative, the loop's root is above
// an f that wants more and below one that wants less.
double LoopSearch::step(double f, double want, double small) noexcept SONORA_RT {
    const double last = moved, before = asked;
    moved = asked = want;
    if (std::fabs(want) <= small) return want;
    (want > 0.0 ? lo : hi) = f;
    if (lo >= hi) (want > 0.0 ? hi : lo) = want > 0.0 ? kNone : -kNone;  // the valves had not settled there
    const bool closed = lo > -kNone && hi < kNone;
    const bool back = want * last < 0.0;
    // Creeping: the same way again and hardly less than the last time, away
    // from a balance the loop has just lost. Each such step goes twice as far
    // as its line says, then four times, until the far side is seen.
    const bool creeps = !back && std::fabs(want) > 0.3 * std::fabs(before);
    along = creeps ? along + 1 : 0;
    if (along > 2) stretch *= 2.0;
    else stretch = 1.0;
    // Not past what a tap gives in a sample, unless the line itself says so.
    const double most = std::max(std::fabs(want), kLongStepV);
    const double by = clamp(stretch * want, -most, most);
    if (closed) {
        // Out of the bracket, or most of the way back: two flat ends of the
        // valves' laws would trade places for ever.
        const bool beyond = !(f + by > lo && f + by < hi);
        if (beyond && !back && halved && !sure) {
            // Twice towards one end: it was set before the valves settled.
            (want > 0.0 ? hi : lo) = want > 0.0 ? kNone : -kNone;
            halved = false;
        } else if (beyond || (back && std::fabs(want) > 0.5 * std::fabs(last))) {
            moved = 0.5 * (lo + hi) - f;
            halved = true;
            return moved;
        } else {
            halved = false;
        }
    }
    moved = by;
    return moved;
}

}  // namespace circuit_detail

}  // namespace sonora::dsp

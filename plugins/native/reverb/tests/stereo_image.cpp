// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reverb's stereo image (quality.json, "reverb"): what the spread stage
// is for. The network alone gives the two outputs the same echoes at the
// same instants with +-1 between them, and feeds both inputs to every line
// alike. These hold the stage to three things at its default (100 %):
// - the first 50 ms of a centred impulse are decorrelated between the
//   sides (the tail after 50 ms is suite.cpp's);
// - an input on one side is louder on that side over those 50 ms, on
//   either side, and more so than with the network alone;
// - the mono fold-down keeps its level: no more loss than two uncorrelated
//   signals have (3 dB) plus a margin, so nothing is cancelled.
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/reverb.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Suite;

constexpr double kFs = 48000.0;
constexpr double kEarlySeconds = 0.05;

// The wet response to a unit impulse on the chosen inputs, 1.2 s.
Chans impulse_response(Suite& s, bool left, bool right, float spread) {
    auto p = s.make();
    measure::apply(*p, {{"mix", 100.0f}, {"predelay", 0.0f}, {"width", 100.0f}, {"spread", spread}});
    p->prepare(kFs, 128, 2);
    Chans x = measure::silence(kFs, 1.2);
    if (left) x[0][0] = 1.0f;
    if (right) x[1][0] = 1.0f;
    return measure::render(*p, x);
}

double energy(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double e = 0.0;
    for (std::size_t i = from; i < to && i < y.size(); ++i) e += static_cast<double>(y[i]) * y[i];
    return e;
}

// How much louder, in dB, the input's own side is over the first 50 ms.
double own_side_db(const Chans& y, std::size_t side) {
    const auto n = static_cast<std::size_t>(kEarlySeconds * kFs);
    return 10.0 * std::log10((energy(y[side], 0, n) + 1e-300) / (energy(y[1 - side], 0, n) + 1e-300));
}

void early_decorrelation(Suite& s) {
    const Chans y = impulse_response(s, true, true, 100.0f);
    const auto n = static_cast<std::size_t>(kEarlySeconds * kFs);
    double lr = 0.0;
    for (std::size_t i = 0; i < n; ++i) lr += static_cast<double>(y[0][i]) * y[1][i];
    const double rho = lr / std::sqrt(energy(y[0], 0, n) * energy(y[1], 0, n) + 1e-300);
    s.check_le("spread 100 %: |interchannel correlation| of the first 50 ms, centred impulse", std::fabs(rho),
               s.bar("reverb.early_correlation"), "");
}

void image_follows_the_input(Suite& s) {
    const double bar = s.bar("reverb.image_side_db");
    for (std::size_t side = 0; side < 2; ++side) {
        const double with = own_side_db(impulse_response(s, side == 0, side == 1, 100.0f), side);
        const double without = own_side_db(impulse_response(s, side == 0, side == 1, 0.0f), side);
        char what[160];
        std::snprintf(what, sizeof what, "spread 100 %%: %s impulse, its own side over the other, first 50 ms",
                      side == 0 ? "left" : "right");
        s.check(what, with, bar, with >= bar, "dB");
        std::snprintf(what, sizeof what, "spread 100 %% against 0 %%: %s impulse, gain in its own side's lead",
                      side == 0 ? "left" : "right");
        s.check(what, with - without, 0.0, with > without, "dB");
    }
}

void mono_fold_down(Suite& s) {
    const Chans y = impulse_response(s, true, true, 100.0f);
    const std::size_t n = y[0].size();
    double fold = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double m = 0.5 * (static_cast<double>(y[0][i]) + y[1][i]);
        fold += m * m;
    }
    const double sides = 0.5 * (energy(y[0], 0, n) + energy(y[1], 0, n));
    s.check_le("spread 100 %: level lost in the mono fold-down, centred impulse",
               10.0 * std::log10((sides + 1e-300) / (fold + 1e-300)), s.bar("reverb.mono_fold_db"), "dB");
}

}  // namespace

void reverb_stereo_image(Suite& s) {
    early_decorrelation(s);
    image_follows_the_input(s);
    mono_fold_down(s);
}

}  // namespace sonora::native::suites

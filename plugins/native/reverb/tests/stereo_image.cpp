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
// And the early pattern that follows the size to the same image bars, to a
// lower ripple than the fixed one, and to times that move with Size.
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
Chans impulse_response(Suite& s, bool left, bool right, float spread, const measure::Config& more = {}) {
    auto p = s.make();
    measure::apply(*p, {{"mix", 100.0f}, {"predelay", 0.0f}, {"width", 100.0f}, {"spread", spread}});
    measure::apply(*p, more);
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

// The early reflections that follow the size (ADR-0388). They hold the image
// bars of the fixed ones at the ends and the middle of Size, move with it,
// and colour the mix less than the fixed comb does.
measure::Config following(float size) { return {{"early_pattern", 1.0f}, {"size", size}}; }

// Standard deviation over third octaves, 150 Hz to 9 kHz, of a unit impulse
// plus its wet signal at `mix`: the ripple the early pattern prints on every
// source alike. Averaged over the sides.
double ripple_db(const Chans& wet, double mix) {
    const std::size_t n = static_cast<std::size_t>(0.08 * kFs);
    double both = 0.0;
    for (const std::vector<float>& side : {wet[0], wet[1]}) {
        std::vector<double> bands;
        for (double f = 150.0; f < 9000.0; f *= std::pow(2.0, 1.0 / 3.0)) {
            double power = 0.0;
            constexpr int kLinesPerBand = 32;
            for (int i = 0; i < kLinesPerBand; ++i) {
                const double w = 2.0 * 3.14159265358979 * f * std::pow(2.0, ((i + 0.5) / kLinesPerBand - 0.5) / 3.0) / kFs;
                double re = 1.0 - mix, im = 0.0;
                for (std::size_t k = 0; k < n; ++k) {
                    re += mix * side[k] * std::cos(w * static_cast<double>(k));
                    im -= mix * side[k] * std::sin(w * static_cast<double>(k));
                }
                power += re * re + im * im;
            }
            bands.push_back(10.0 * std::log10(power / kLinesPerBand));
        }
        double mean = 0.0, var = 0.0;
        for (double b : bands) mean += b / static_cast<double>(bands.size());
        for (double b : bands) var += (b - mean) * (b - mean) / static_cast<double>(bands.size());
        both += 0.5 * std::sqrt(var);
    }
    return both;
}

void early_follows_size(Suite& s) {
    char what[160];
    for (float size : {20.0f, 70.0f, 100.0f}) {
        const Chans y = impulse_response(s, true, true, 100.0f, following(size));
        const auto n = static_cast<std::size_t>(kEarlySeconds * kFs);
        double lr = 0.0;
        for (std::size_t i = 0; i < n; ++i) lr += static_cast<double>(y[0][i]) * y[1][i];
        const double rho = lr / std::sqrt(energy(y[0], 0, n) * energy(y[1], 0, n) + 1e-300);
        std::snprintf(what, sizeof what, "early follows size, %.0f %%: |interchannel correlation|, first 50 ms",
                      static_cast<double>(size));
        s.check_le(what, std::fabs(rho), s.bar("reverb.early_correlation"), "");
        for (std::size_t side = 0; side < 2; ++side) {
            const double own = own_side_db(impulse_response(s, side == 0, side == 1, 100.0f, following(size)), side);
            std::snprintf(what, sizeof what, "early follows size, %.0f %%: %s impulse, its own side over the other",
                          static_cast<double>(size), side == 0 ? "left" : "right");
            s.check(what, own, s.bar("reverb.image_side_db"), own >= s.bar("reverb.image_side_db"), "dB");
        }
    }
    for (float size : {70.0f, 100.0f}) {
        const double cluster = ripple_db(impulse_response(s, true, true, 100.0f, following(size)), 0.25);
        const double fixed = ripple_db(impulse_response(s, true, true, 100.0f, {{"size", size}}), 0.25);
        std::snprintf(what, sizeof what, "early follows size, %.0f %%: third-octave ripple at mix 25 %% (fixed: %.2f)",
                      static_cast<double>(size), fixed);
        s.check(what, cluster, s.bar("reverb.early_ripple_db"),
                cluster <= s.bar("reverb.early_ripple_db") && cluster < fixed, "dB");
    }
}

// What the early field alone is: the response with it minus the one without.
std::vector<float> early_alone(Suite& s, const measure::Config& c) {
    measure::Config off = c;
    off.push_back({"early", 0.0f});
    const Chans with = impulse_response(s, true, false, 100.0f, c), without = impulse_response(s, true, false, 100.0f, off);
    std::vector<float> e(with[0].size());
    for (std::size_t i = 0; i < e.size(); ++i) e[i] = with[0][i] - without[0][i];
    return e;
}

// The time by which 90 % of the early energy has arrived.
double early_ms(const std::vector<float>& e) {
    const double all = energy(e, 0, e.size());
    double so_far = 0.0;
    for (std::size_t i = 0; i < e.size(); ++i) {
        so_far += static_cast<double>(e[i]) * e[i];
        if (so_far >= 0.9 * all) return static_cast<double>(i) / kFs * 1e3;
    }
    return 0.0;
}

void early_times(Suite& s) {
    const double fixed_small = early_ms(early_alone(s, {{"size", 10.0f}}));
    const double fixed_large = early_ms(early_alone(s, {{"size", 100.0f}}));
    s.check("early fixed: size moves its 90 % time by", std::fabs(fixed_large - fixed_small), 0.1,
            fixed_large > 0.0 && std::fabs(fixed_large - fixed_small) <= 0.1, "ms");
    const double small = early_ms(early_alone(s, following(10.0f))), large = early_ms(early_alone(s, following(100.0f)));
    s.check("early follows size: 90 % time at size 100 % over size 10 %", large / (small + 1e-9), 1.5,
            small > 0.0 && large > 1.5 * small, "x");
}

}  // namespace

void reverb_stereo_image(Suite& s) {
    early_follows_size(s);
    early_times(s);
    early_decorrelation(s);
    image_follows_the_input(s);
    mono_fold_down(s);
}

}  // namespace sonora::native::suites

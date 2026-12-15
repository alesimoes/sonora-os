// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_pitch.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kMinHz = 30.0, kMaxHz = 1400.0;
constexpr double kGridCents = 10.0;
constexpr int kMaxHarmonics = 16;
constexpr double kDecay = 0.85;
// What a winner's average weighted contrast must reach against the
// spectrum's mean level: noise scores well under it.
constexpr double kFloor = 1.0;
// Harmonics 1, 5, 7 over 2, 3, 4 below this: the series is a power chord's.
constexpr double kPowerRho = 0.25;
constexpr double kPeelShare = 0.5;
constexpr double kFifth = 1.4983070768766815;   // 2^(7/12)

int harmonics(double f0) { return std::min(kMaxHarmonics, static_cast<int>(kSalienceTopHz / f0)); }

double contrast(const Spectrum& s, double hz, double spacing) {
    return std::max(0.0, s.at(hz) - 0.5 * (s.at(hz - 0.5 * spacing) + s.at(hz + 0.5 * spacing)));
}

double weights(int h) {
    double sum = 0.0, w = 1.0;
    for (int i = 0; i < h; ++i, w *= kDecay) sum += w;
    return sum;
}

bool related(double a, double b) {
    for (const double r : {1.0, 2.0, 0.5, 3.0, 1.0 / 3.0, 1.5, 2.0 / 3.0, 4.0, 0.25})
        if (std::fabs(1200.0 * std::log2(a / (b * r))) < 60.0) return true;
    return false;
}

std::vector<double> grid() {
    std::vector<double> g;
    for (double c = 0.0; kMinHz * std::exp2(c / 1200.0) <= kMaxHz; c += kGridCents) g.push_back(kMinHz * std::exp2(c / 1200.0));
    return g;
}

double ratio_147_234(const Spectrum& s, double c) {
    double odd = 0.0, even = 0.0;
    for (const int h : {1, 5, 7}) odd += contrast(s, h * c, c);
    for (const int h : {2, 3, 4}) even += contrast(s, h * c, c);
    return even > 0.0 ? odd / even : 1.0;
}

// Masks every multiple of `base` (a quarter of its spacing each side).
void mask_series(Spectrum& s, double base) {
    for (double h = base; h < kSalienceTopHz * 1.2; h += base) {
        const double lo = (h - 0.25 * base) / s.bin_hz, hi = (h + 0.25 * base) / s.bin_hz;
        for (std::size_t k = static_cast<std::size_t>(std::max(0.0, lo)); k < s.mag.size() && double(k) <= hi; ++k)
            s.mag[k] = 0.0;
    }
}

void peel(const Spectrum& s, double first_salience, double grid_base, Voicing& v) {
    Spectrum rest = s;
    mask_series(rest, grid_base);
    while (v.voices_hz.size() < api::kMaxLayerVoices) {
        double sal = 0.0, margin = 0.0;
        const double f = best_candidate(rest, sal, margin);
        if (f < kLowestSingleHz || sal < kPeelShare * first_salience) return;
        for (const double have : v.voices_hz)
            if (std::fabs(1200.0 * std::log2(f / have)) < 60.0) return;
        v.voices_hz.push_back(f);
        ++v.peeled;
        mask_series(rest, f);
    }
}

bool near_ratio(double a, double b, double r) { return std::fabs(1200.0 * std::log2(a / (b * r))) < 60.0; }

// The winner and the first peeled voice, read as one sound when they are.
// A power chord's fifth often wins the salience (its series and the root's
// share every other partial); the root, or its octave, is then what peels
// first: that is the chord, root a fifth under the winner, and its
// confidence is the template's match, the root's salience against the
// fifth's. A winner that is the 2nd, 3rd or 4th harmonic of the peeled
// voice (a palm-muted low string whose fundamental is weak in the window)
// is that one note at the peeled pitch.
void resolve_first_peel(const Spectrum& s, double winner_salience, Voicing& v) {
    const double c = v.voices_hz[0], p = v.voices_hz[1];
    if (near_ratio(c, p, 1.5) || near_ratio(c, p, 0.75)) {
        const double root = c / kFifth;
        v.voices_hz = {root, c, 2.0 * root};
        v.power_chord = true;
        v.peeled = 0;
        v.margin = std::clamp(salience(s, p) / winner_salience, 0.0, 1.0);
        return;
    }
    for (const double k : {2.0, 3.0, 4.0})
        if (near_ratio(c, p, k) && p >= kLowestSingleHz) {
            v.voices_hz = {p};
            v.peeled = 0;
            return;
        }
}

// The fundamental under a winner that is its k-th harmonic: a low note
// high-passed (the layer's low cut, a thin pickup) keeps harmonics 2-5 but
// loses its fundamental, and a sparse upper series then outscores the full
// one. f = c / k is the note when its partials that c's own series cannot
// explain (h * f, h not a multiple of k) carry at least half of c's peak,
// and its series is not a power chord's.
double missing_fundamental(const Spectrum& s, double c) {
    const double own = contrast(s, c, c);
    for (const int k : {5, 4, 3, 2}) {
        const double f = c / k;
        if (f < kLowestSingleHz) continue;
        double evidence = 0.0;
        for (int h = 2; h <= 8 && h * f < kSalienceTopHz; ++h)
            if (h % k != 0) evidence += contrast(s, h * f, f);
        if (evidence >= 0.5 * own && ratio_147_234(s, f) >= kPowerRho) return f;
    }
    return c;
}

// The margin of a fundamental found under the winner: its harmonics are no
// rivals (the winner's own margin counted the 5th harmonic as one), so the
// best candidate outside its series and subharmonics is.
double series_margin(const Spectrum& s, double f, double winner_salience) {
    static const std::vector<double> g = grid();
    double second = 0.0;
    for (const double x : g) {
        bool own = false;
        for (int h = 1; h <= 8 && !own; ++h) own = near_ratio(x, f, h);
        own = own || near_ratio(x, f, 0.5) || near_ratio(x, f, 1.0 / 3.0);
        if (!own) second = std::max(second, salience(s, x));
    }
    return std::clamp((winner_salience - second) / winner_salience, 0.0, 1.0);
}

}  // namespace

double salience(const Spectrum& s, double f0) {
    double sum = 0.0, w = 1.0;
    const int n = harmonics(f0);
    for (int h = 1; h <= n; ++h, w *= kDecay) sum += w * contrast(s, h * f0, f0);
    return sum;
}

double best_candidate(const Spectrum& s, double& salience_out, double& margin_out) {
    salience_out = margin_out = 0.0;
    if (s.mag.empty()) return 0.0;
    static const std::vector<double> g = grid();
    std::vector<double> sal(g.size());
    std::size_t best = 0;
    for (std::size_t i = 0; i < g.size(); ++i) {
        sal[i] = salience(s, g[i]);
        if (sal[i] > sal[best]) best = i;
    }
    const double level = s.mean(60.0, kSalienceTopHz);
    if (!(sal[best] > kFloor * level * weights(harmonics(g[best])))) return 0.0;
    // A parabola through the winner and its two neighbours, in cents.
    double hz = g[best];
    if (best > 0 && best + 1 < g.size()) {
        const double a = sal[best - 1], b = sal[best], c = sal[best + 1];
        const double den = a - 2.0 * b + c;
        if (den < 0.0) hz *= std::exp2(std::clamp(0.5 * (a - c) / den, -0.5, 0.5) * kGridCents / 1200.0);
    }
    double second = 0.0;
    for (std::size_t i = 0; i < g.size(); ++i)
        if (!related(g[i], hz)) second = std::max(second, sal[i]);
    salience_out = sal[best];
    margin_out = std::clamp((sal[best] - second) / sal[best], 0.0, 1.0);
    return hz;
}

Voicing analyse_voicing(const Spectrum& s) {
    Voicing v;
    double sal = 0.0;
    const double c = best_candidate(s, sal, v.margin);
    if (c <= 0.0) return v;
    v.found = true;
    v.base_hz = c;
    double grid_base = c;
    const bool half_root = c < kLowestSingleHz || ratio_147_234(s, c) < kPowerRho;
    const bool fifth_above = contrast(s, 1.5 * c, 0.5 * c) > 0.5 * contrast(s, c, c) && contrast(s, c, c) > 0.0;
    if (half_root) {
        const double root = 2.0 * c;
        v.voices_hz = {root, root * kFifth, 2.0 * root};
        v.power_chord = true;
    } else if (fifth_above) {
        v.voices_hz = {c, c * kFifth, 2.0 * c};
        v.power_chord = true;
        grid_base = 0.5 * c;
    } else {
        const double f = missing_fundamental(s, c);
        if (f != c) v.margin = series_margin(s, f, sal);
        v.voices_hz = {f};
        grid_base = f;
    }
    peel(s, sal, grid_base, v);
    if (!v.power_chord && v.peeled > 0) resolve_first_peel(s, sal, v);
    return v;
}

}  // namespace sonora::analyze::guitar_layer

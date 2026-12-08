// SPDX-License-Identifier: GPL-3.0-or-later
//
// The key of a sung line (ADR-0360 section 2.4): the duration-weighted
// pitch-class histogram of the notes, corrected for the singer's own tuning,
// correlated with the 24 Krumhansl-Kessler profiles (C. L. Krumhansl,
// Cognitive Foundations of Musical Pitch, Oxford, 1990, table 2.1).
#include <algorithm>
#include <array>
#include <cmath>

#include "sonora/pitch/analysis.h"

namespace sonora::pitch {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::array<double, 12> kMajor = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09,
                                           2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr std::array<double, 12> kMinor = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53,
                                           2.54, 4.75, 3.98, 2.69, 3.34, 3.17};

// The circular mean of the notes' offsets from the equal-tempered grid, so a
// singer who is consistently flat does not smear into two classes.
double tuning_semitones(const std::vector<VoiceNote>& notes) {
    double c = 0.0, s = 0.0;
    for (const VoiceNote& n : notes) {
        const double w = double(n.end - n.start);
        c += w * std::cos(2.0 * kPi * n.median_cents / 100.0);
        s += w * std::sin(2.0 * kPi * n.median_cents / 100.0);
    }
    return std::atan2(s, c) / (2.0 * kPi);
}

double correlation(const std::array<double, 12>& chroma, const std::array<double, 12>& profile,
                   int tonic) {
    double mc = 0.0, mp = 0.0;
    for (int i = 0; i < 12; ++i) mc += chroma[std::size_t(i)] / 12.0, mp += profile[std::size_t(i)] / 12.0;
    double sxy = 0.0, sxx = 0.0, syy = 0.0;
    for (int i = 0; i < 12; ++i) {
        const double x = chroma[std::size_t((i + tonic) % 12)] - mc;
        const double y = profile[std::size_t(i)] - mp;
        sxy += x * y, sxx += x * x, syy += y * y;
    }
    return sxx > 1e-12 ? sxy / std::sqrt(sxx * syy) : 0.0;
}

}  // namespace

KeyEstimate estimate_key(const std::vector<VoiceNote>& notes) {
    KeyEstimate out;
    std::array<double, 12> chroma{};
    double total = 0.0;
    const double tuning = tuning_semitones(notes);
    for (const VoiceNote& n : notes) {
        if (n.end <= n.start || !std::isfinite(n.median_cents)) continue;
        const long semitone = std::lround(n.median_cents / 100.0 - tuning) + 9;  // A is class 9
        chroma[std::size_t(((semitone % 12) + 12) % 12)] += double(n.end - n.start);
        total += double(n.end - n.start);
    }
    if (total <= 0.0) return out;

    // Confidence is about the set of degrees the editor would snap to, which
    // a major key shares with its relative minor: `set` names it by its
    // major tonic, and the runner-up is the best key of another set.
    std::array<double, 12> by_set;
    by_set.fill(-1.0);
    double best = -2.0;
    for (int tonic = 0; tonic < 12; ++tonic) {
        for (const bool minor : {false, true}) {
            const double r = correlation(chroma, minor ? kMinor : kMajor, tonic);
            double& set = by_set[std::size_t(minor ? (tonic + 3) % 12 : tonic)];
            set = std::max(set, r);
            if (r > best) best = r, out.tonic = tonic, out.minor = minor;
        }
    }
    const int winner = out.minor ? (out.tonic + 3) % 12 : out.tonic;
    double second = -1.0;
    for (int s = 0; s < 12; ++s)
        if (s != winner) second = std::max(second, by_set[std::size_t(s)]);

    // The share of the headroom over the runner-up, weighted by how much of
    // the singing lies in the winner's scale, and by the evidence: fewer than
    // five pitch classes fit too many keys to name one.
    constexpr int kMajorSteps[7] = {0, 2, 4, 5, 7, 9, 11};
    double inside = 0.0;
    for (const int step : kMajorSteps) inside += chroma[std::size_t((winner + step) % 12)] / total;
    int classes = 0;
    for (const double w : chroma) classes += w >= 0.03 * total ? 1 : 0;
    const double evidence = std::clamp((classes - 2) / 3.0, 0.0, 1.0);
    const double margin = std::clamp((best - second) / std::max(1e-9, 1.0 - second), 0.0, 1.0);
    const double coverage = std::clamp((inside - 0.8) / 0.2, 0.0, 1.0);
    const double fit = std::clamp((best - 0.5) / 0.35, 0.0, 1.0);
    // Margin alone is small even for a clearly diatonic line (neighbouring
    // keys differ by one note), so coverage and fit carry half the figure.
    out.confidence = evidence * (0.5 * std::min(1.0, margin / 0.35) + 0.5 * coverage * fit);
    return out;
}

}  // namespace sonora::pitch

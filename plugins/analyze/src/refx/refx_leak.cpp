// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_leak.h"

#include <algorithm>
#include <cmath>

#include "refx_signal.h"

namespace sonora::analyze {

namespace {

constexpr double kFrameS = 0.02;
constexpr double kFloorDb = -60.0;
constexpr double kDecile = 0.1;
constexpr std::size_t kMinLoudFrames = 10;
constexpr double kVisibleFloor = 0.7;  // s under 70 % of its playing level while k is loud: gaps of its own

// Mean square per frame of the channel average.
std::vector<double> frame_power(const SeparationOutput& sep, const SeparatedStem& s) {
    const std::size_t ch = static_cast<std::size_t>(std::max(sep.channels, 1));
    const std::size_t frames = std::min<std::size_t>(static_cast<std::size_t>(sep.frames), s.samples.size() / ch);
    const std::size_t hop = std::max<std::size_t>(1, static_cast<std::size_t>(kFrameS * sep.sample_rate));
    std::vector<double> p;
    for (std::size_t f = 0; f + hop <= frames; f += hop) {
        double e = 0.0;
        for (std::size_t i = f; i < f + hop; ++i) {
            double m = 0.0;
            for (std::size_t c = 0; c < ch; ++c) m += s.samples[i * ch + c];
            m /= double(ch);
            e += m * m;
        }
        p.push_back(e / double(hop));
    }
    return p;
}

double mean(const std::vector<double>& v) {
    double s = 0.0;
    for (double x : v) s += x;
    return v.empty() ? 0.0 : s / double(v.size());
}

// Regression of p_s on p_k with an intercept: the share of s's mean power
// that moves with k, cov / var(k) * mean(k) / mean(s), in 0..1.
double regression_leak(const std::vector<double>& ps, const std::vector<double>& pk, double mean_s) {
    const std::size_t n = std::min(ps.size(), pk.size());
    const double ms = mean(ps), mk = mean(pk);
    double cov = 0.0, var = 0.0;
    for (std::size_t t = 0; t < n; ++t) {
        cov += (ps[t] - ms) * (pk[t] - mk);
        var += (pk[t] - mk) * (pk[t] - mk);
    }
    if (var <= 0.0 || mean_s <= 0.0) return 0.0;
    return std::min(std::max(cov / var, 0.0) * mk / mean_s, 1.0);
}

// Leaked fraction of s's mean power coming from k, in 0..1. Two regimes.
// When s is far quieter than its own playing level (its 90th percentile)
// during k's loud frames, s has gaps of its own there and what is left is the
// leak: the lower decile of p_s / p_k. When s plays on whatever k does, no
// floor is visible and the share of s's power that follows k's envelope is
// the estimate (independent steady stems then read as clean, a bleed that
// follows k reads as leaking).
double leak_from(const std::vector<double>& ps, const std::vector<double>& pk, double mean_s) {
    const std::size_t n = std::min(ps.size(), pk.size());
    const double med = refx::percentile(pk, 0.5);
    std::vector<double> ratio, while_loud;
    for (std::size_t t = 0; t < n; ++t)
        if (pk[t] > med && pk[t] > 1e-12) {
            ratio.push_back(ps[t] / pk[t]);
            while_loud.push_back(ps[t]);
        }
    if (ratio.size() < kMinLoudFrames || mean_s <= 0.0) return 0.0;
    if (refx::percentile(while_loud, kDecile) < kVisibleFloor * refx::percentile(ps, 0.9))
        return std::min(refx::percentile(ratio, kDecile) * mean(pk) / mean_s, 1.0);
    return regression_leak(ps, pk, mean_s);
}

}  // namespace

bool RefxEnvelopeLeakEstimator::estimate(const SeparationOutput& sep, std::vector<RefxStemLeak>& out,
                                         std::string& error) {
    if (sep.sample_rate <= 0.0 || sep.channels < 1) {
        error = "leak: separation output has no rate or channels";
        return false;
    }
    std::vector<std::vector<double>> power;
    for (const auto& s : sep.stems) power.push_back(frame_power(sep, s));
    out.clear();
    for (std::size_t s = 0; s < power.size(); ++s) {
        const double mean_s = mean(power[s]);
        RefxStemLeak r{kFloorDb, 0.0};
        if (mean_s > 1e-12) {
            double fraction = 0.0;
            for (std::size_t k = 0; k < power.size(); ++k)
                if (k != s) fraction += leak_from(power[s], power[k], mean_s);
            r.leak_db = std::min(0.0, std::max(10.0 * std::log10(std::max(fraction, 1e-6)), kFloorDb));
            r.confidence = std::min(1.0, std::max(0.0, (-r.leak_db - 6.0) / 24.0));
        }
        out.push_back(r);
    }
    return true;
}

}  // namespace sonora::analyze

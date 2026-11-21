// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>

#include "refx_descriptors.h"
#include "refx_signal.h"

namespace sonora::analyze {

namespace {

using refx::band;
using refx::cross_correlation;

constexpr double kFloorDb = -60.0;  // a mono stem has no side; keep the number finite
constexpr double kHaasMaxMs = 30.0;

double ratio_db(const std::vector<double>& side, const std::vector<double>& mid) {
    double es = 0.0, em = 0.0;
    for (std::size_t i = 0; i < side.size(); ++i) {
        es += side[i] * side[i];
        em += mid[i] * mid[i];
    }
    if (em <= 0.0 && es <= 0.0) return kFloorDb;
    return std::min(std::max(10.0 * std::log10(std::max(es, 1e-20) / std::max(em, 1e-20)), kFloorDb), -kFloorDb);
}

// Correlation of 0.5 s blocks that are not silent, to read the quiet and
// loud parts alike: a pad wide only in its sustain still shows.
std::vector<double> block_correlations(const RefxStereo& s) {
    const std::size_t block = std::max<std::size_t>(1, static_cast<std::size_t>(0.5 * s.sample_rate));
    double peak_e = 0.0;
    std::vector<double> out, energy;
    for (std::size_t b = 0; b + block <= s.left.size(); b += block) {
        double lr = 0.0, ll = 0.0, rr = 0.0;
        for (std::size_t i = b; i < b + block; ++i) {
            lr += double(s.left[i]) * double(s.right[i]);
            ll += double(s.left[i]) * double(s.left[i]);
            rr += double(s.right[i]) * double(s.right[i]);
        }
        const double e = ll + rr;
        peak_e = std::max(peak_e, e);
        energy.push_back(e);
        out.push_back(ll > 0.0 && rr > 0.0 ? lr / std::sqrt(ll * rr) : 0.0);
    }
    std::vector<double> kept;
    for (std::size_t i = 0; i < out.size(); ++i)
        if (energy[i] > peak_e * 1e-5) kept.push_back(out[i]);  // within 50 dB of the loudest block
    return kept;
}

// Peak of |r| within +-kHaasMaxMs, with parabolic interpolation (the usual
// three-point fit of a sampled peak) so a lag between samples is not rounded.
void haas(const RefxStereo& s, double& lag_ms, double& peak) {
    lag_ms = 0.0;
    peak = 0.0;
    const RefxStereo ex = refx::loudest_excerpt(s, kRefxExcerptS);
    const std::size_t max_lag = static_cast<std::size_t>(kHaasMaxMs * 1e-3 * ex.sample_rate);
    std::vector<double> l(ex.left.begin(), ex.left.end()), r(ex.right.begin(), ex.right.end());
    const auto xc = cross_correlation(l, r, max_lag);
    std::size_t at = max_lag;
    for (std::size_t i = 0; i < xc.size(); ++i)
        if (std::fabs(xc[i]) > std::fabs(xc[at])) at = i;
    double frac = 0.0;
    if (at > 0 && at + 1 < xc.size()) {
        const double a = xc[at - 1], b = xc[at], c = xc[at + 1];
        const double den = a - 2.0 * b + c;
        if (std::fabs(den) > 1e-12) frac = std::min(std::max(0.5 * (a - c) / den, -0.5), 0.5);
    }
    lag_ms = (double(at) - double(max_lag) + frac) * 1000.0 / ex.sample_rate;
    peak = xc[at];
}

}  // namespace

bool RefxWidthDescriptor::describe(const RefxStemAudio& stem, double, RefxEffect& out, std::string& error) {
    const RefxStereo& a = stem.audio;
    out = RefxEffect{};
    out.kind = RefxKind::Width;
    out.method = RefxMethod::Dsp;
    if (a.left.size() != a.right.size()) {
        error = "width: channels differ in length";
        return false;
    }
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (std::size_t i = 0; i < a.left.size(); ++i) {
        lr += double(a.left[i]) * double(a.right[i]);
        ll += double(a.left[i]) * double(a.left[i]);
        rr += double(a.right[i]) * double(a.right[i]);
    }
    if (ll <= 0.0 || rr <= 0.0 || a.sample_rate <= 0.0) {
        out.grade = RefxGrade::NotReached;
        out.reason = "silent or one-sided stem: no stereo image to measure";
        return true;
    }
    std::vector<double> mid, side;
    refx::mid_side(a, mid, side);
    const double rate = a.sample_rate;
    auto region = [&](double lo, double hi) {
        return ratio_db(band(side, rate, lo, hi), band(mid, rate, lo, hi));
    };
    double lag_ms = 0.0, peak = 0.0;
    haas(a, lag_ms, peak);
    const auto blocks = block_correlations(a);
    out.params = {{"correlation", lr / std::sqrt(ll * rr)},
                  {"correlation_p5", refx::percentile(blocks, 0.05)},
                  {"side_mid_db", ratio_db(side, mid)},
                  {"side_mid_db_low", region(0.0, 250.0)},
                  {"side_mid_db_mid", region(250.0, 4000.0)},
                  {"side_mid_db_high", region(4000.0, 0.0)},
                  {"haas_lag_ms", lag_ms},
                  {"haas_peak", peak}};
    out.grade = RefxGrade::Approximate;
    out.reason = stem.leak_db > refx::kLeakApproxDb
                     ? "measured on a stem that leaks other stems; the image includes their placement"
                     : "measured on the separated stem, not yet searched";
    return true;
}

}  // namespace sonora::analyze

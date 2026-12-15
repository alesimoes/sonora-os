// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_match.h"

#include <algorithm>
#include <cmath>

#include "gr_metrics.h"
#include "gr_render.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

using spectral_match::GainCurve;

constexpr double kLoudnessHoldLu = 0.25;  // inside the contract's 0.5 LU
constexpr int kStallPasses = 8;           // passes without 0.05 dB of progress, once a limit is hit

bool mean_power(const StereoBuffer& b, std::vector<double>& p) {
    std::vector<double> l, r;
    if (!spectral_match::power_spectrum(b.l, l) || !spectral_match::power_spectrum(b.r, r)) return false;
    p.resize(l.size());
    for (std::size_t k = 0; k < p.size(); ++k) p[k] = 0.5 * (l[k] + r[k]);
    return true;
}

void trim(GainCurve& g, double db) {
    for (float& v : g.gain_db) v = static_cast<float>(v + db);
    spectral_match::clamp_curve(g);
}

}  // namespace

bool filter_stereo(const GainCurve& g, spectral_match::Phase phase, const StereoBuffer& in, StereoBuffer& out,
                   std::string& error) {
    std::vector<float> ir;
    if (!spectral_match::design_filter(g, phase, ir, error)) return false;
    out.rate = in.rate;
    return spectral_match::apply_filter(in.l, ir, phase, out.l, error) && spectral_match::apply_filter(in.r, ir, phase, out.r, error);
}

bool run_match(const StereoBuffer& excerpt, const std::vector<api::RebuildLayer>& layers,
               const std::vector<double>& deviation_bins, const MatchSettings& s, MatchOutcome& out, bool& cancelled,
               std::string& error) {
    cancelled = false;
    std::vector<double> src, target;
    if (!mean_power(excerpt, src)) {
        error = "guitar rebuild: the bounce is too short for the spectral match (needs 2.7 s)";
        return false;
    }
    SignalMeasure before;
    if (!measure_signal(excerpt, before, error)) return false;
    if (deviation_bins.size() != src.size()) {
        error = "guitar rebuild: the match target is not on the filter's grid";
        return false;
    }
    target = src;
    for (std::size_t k = 0; k < target.size(); ++k) target[k] *= std::pow(10.0, deviation_bins[k] / 10.0);

    api::RebuildProposal chain;  // layers only: they hang off the filtered track
    chain.layers = layers;
    ProposalRenderer renderer;
    spectral_match::LoopSettings loop;
    loop.tolerance_db = 0.7 * s.tolerance_db;  // aim inside the tolerance the proposal is judged on
    // Which lines carry signal is the bounce's, once: a line the filter cuts far
    // down must not turn into "nothing to match" and freeze there.
    const spectral_match::LineMask mask = spectral_match::match_lines(src, excerpt.rate, loop);
    GainCurve g = spectral_match::flat_curve(excerpt.rate);
    double best_err = 1e9;
    int since_progress = 0, pass = 0;
    out = MatchOutcome{};
    out.floor_runs = spectral_match::floor_runs(mask, excerpt.rate);
    for (pass = 1; pass <= std::max(1, s.max_passes); ++pass) {
        if (s.cancel && s.cancel->load()) return cancelled = true;
        const GainCurve used = g;  // the curve that makes this pass's render
        StereoBuffer matched, summed;
        if (!filter_stereo(used, s.phase, excerpt, matched, error)) return false;
        if (!renderer.render(chain, matched, summed, error)) return false;
        std::vector<double> got;
        SignalMeasure m;
        if (!mean_power(summed, got) || !measure_signal(summed, m, error)) {
            if (error.empty()) error = "guitar rebuild: could not measure the matched bounce";
            return false;
        }
        const double delta_lu = m.lufs - before.lufs;
        const spectral_match::PassResult r = spectral_match::update_curve(g, target, got, loop, mask);  // moves g unless within
        const bool held = std::fabs(delta_lu) <= kLoudnessHoldLu;
        const bool indices_ok = m.m.mud_index_db <= s.mud_limit_db && m.m.harsh_index_db <= s.harsh_limit_db;
        const double err = std::max({r.max_error_db, held ? 0.0 : s.tolerance_db + std::fabs(delta_lu), indices_ok ? 0.0 : s.tolerance_db + 0.1});
        if (err < best_err - 0.05) since_progress = 0;
        else ++since_progress;
        if (err < best_err) {
            best_err = err;
            out.gain = used;
            out.max_error_db = r.max_error_db;
            out.clamped = r.clamped;
            out.capped = r.capped;
            out.result = std::move(summed);
        }
        if (r.within && held && indices_ok) {
            out.stop = api::RebuildStop::WithinTolerance;
            break;
        }
        if (r.within && !indices_ok) loop.tolerance_db = std::max(0.15, loop.tolerance_db * 0.6);  // shape fits, mud or harsh does not
        if (!held) trim(g, -delta_lu);
        if (r.clamped > 0 && since_progress >= kStallPasses) break;  // the filter's range is spent
    }
    out.passes = std::min(pass, std::max(1, s.max_passes));
    return true;
}

}  // namespace sonora::analyze::guitar_rebuild

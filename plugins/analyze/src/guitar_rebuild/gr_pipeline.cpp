// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_pipeline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gr_curves.h"
#include "gr_limits_report.h"
#include "gr_reference.h"
#include "gr_wide.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

// The target as a curve on the guitar's own loudness: the loop holds loudness, so
// what it can reach is the target shape at the guitar's level, and the contract
// judges the two curves as they are. (Power-weighted: a band holds lines in
// proportion to its frequency.)
FineCurve at_loudness_of(const FineCurve& target, const FineCurve& current) {
    double a = 0.0, b = 0.0;
    for (std::size_t i = 0; i < target.db.size(); ++i) {
        a += target.hz[i] * std::pow(10.0, target.db[i] / 10.0);
        b += current.hz[i] * std::pow(10.0, current.db[i] / 10.0);
    }
    FineCurve o = target;
    const double off = 10.0 * std::log10(a / b);
    for (double& v : o.db) v -= off;
    return o;
}

// Band power of a fine curve (a log grid: each point stands for a width in
// proportion to its frequency), in dB.
double curve_band_db(const FineCurve& c, double lo, double hi) {
    double sum = 0.0;
    for (std::size_t i = 0; i < c.db.size(); ++i)
        if (c.hz[i] >= lo && c.hz[i] < hi) sum += c.hz[i] * std::pow(10.0, c.db[i] / 10.0);
    return 10.0 * std::log10(std::max(sum, 1e-30));
}

// The mud index the asked curve stands for, calibrated on the guitar's own
// measured index, so the two share a reference point.
double asked_mud_db(const FineCurve& asked, const FineCurve& cur, double cur_mud_db) {
    auto mud = [](const FineCurve& c) { return curve_band_db(c, 200.0, 500.0) - curve_band_db(c, 1000.0, 4000.0); };
    return cur_mud_db + mud(asked) - mud(cur);
}

// Cuts 200-500 Hz (tapering over a half octave each side) in `dev` and `asked`
// until the asked curve's mud index is inside the reference's. Returns the cut.
double correct_mud(FineCurve& asked, std::vector<double>& dev, const FineCurve& cur, double cur_mud_db, double ref_mud_db) {
    auto weight = [](double hz) {
        if (hz <= 140.0 || hz >= 710.0) return 0.0;
        if (hz >= 200.0 && hz <= 500.0) return 1.0;
        const double t = hz < 200.0 ? (hz - 140.0) / 60.0 : (710.0 - hz) / 210.0;
        return t * t * (3.0 - 2.0 * t);
    };
    double cut = 0.0;
    for (int it = 0; it < 8; ++it) {
        const double excess = asked_mud_db(asked, cur, cur_mud_db) - (ref_mud_db + 0.4);
        if (excess <= 0.0 || cut >= 12.0) break;
        const double step = std::min(excess, 12.0 - cut);
        for (std::size_t i = 0; i < dev.size(); ++i) {
            const double d = step * weight(asked.hz[i]);
            dev[i] -= d;
            asked.db[i] -= d;
        }
        cut += step;
    }
    return cut;
}

api::RebuildMeasure with_curve(const api::RebuildMeasure& m, const FineCurve& c) {
    api::RebuildMeasure o = m;
    o.curve = to_api_curve(c);
    return o;
}

}  // namespace

bool run_guitar_rebuild(const StereoBuffer& reference_region, const StereoBuffer& bounce, const PipelineOptions& opt,
                        PipelineResult& out, bool& cancelled, std::string& error) {
    cancelled = false;
    StereoBuffer excerpt = bounce;
    keep_loudest_seconds(excerpt, opt.excerpt_seconds);

    StereoBuffer isolated;
    if (!isolate_reference(reference_region, opt.isolate, isolated, error)) return false;
    SignalMeasure ref, cur;
    FineCurve ref_fine, cur_fine, ref_wide, cur_wide;
    if (!measure_reference(isolated, ref, error) || !measure_signal(excerpt, cur, error) ||
        !measure_fine(isolated, true, ref_fine, error) || !measure_fine(excerpt, false, cur_fine, error) ||
        !measure_wide(isolated, true, ref_wide, error) || !measure_wide(excerpt, false, cur_wide, error))
        return false;
    ref_fine = smooth_curve(ref_fine);
    cur_fine = smooth_curve(cur_fine);
    ref_wide = smooth_curve(ref_wide);
    cur_wide = smooth_curve(cur_wide);

    api::RebuildProposal& p = out.proposal;
    p = api::RebuildProposal{};
    if (opt.isolate == IsolateMode::Hpss)
        p.notes.push_back("the reference guitars were isolated with a harmonic/percussive split: an approximation in a dense mix");
    else if (opt.isolate == IsolateMode::None)
        p.notes.push_back("the reference was measured as it is, without isolating the guitars");
    const api::RebuildMeasure target = target_from_reference(ref, cur, p.notes);
    const FineCurve target_fine = fine_target(ref_fine, cur_fine);
    p.current = with_curve(cur.m, cur_fine);
    // The target curve is what the filter is asked for: the whole deviation from
    // 25 Hz to 16 kHz (owner, 2026-12-15; gr_wide.h), on the guitar, unclamped.
    const FineCurve target_wide = wide_target(ref_wide, cur_wide);
    std::vector<double> dev_mut = wide_deviation(target_wide, cur_wide);
    FineCurve asked_wide = cur_wide;
    for (std::size_t i = 0; i < dev_mut.size(); ++i) asked_wide.db[i] += dev_mut[i];
    // Mud stays judged against the reference (plan: mud <= reference + 1 dB). Where the
    // asked curve would leave it higher (smoothing, bands under the floor), the solver
    // cuts 200-500 Hz further until the curve reaches it.
    const double mud_cut_db = correct_mud(asked_wide, dev_mut, cur_wide, cur.m.mud_index_db, target.mud_index_db);
    const FineCurve asked = to_display_grid(asked_wide);
    p.target = with_curve(target, at_loudness_of(asked, cur_fine));
    if (mud_cut_db > 0.0 && p.notes.size() < api::kMaxRebuildNotes) {
        char buf[150];
        std::snprintf(buf, sizeof buf, "200-500 Hz is cut %.1f dB past the reference curve so the mud index stays within the reference's", mud_cut_db);
        p.notes.push_back(buf);
    }
    p.tolerance_db = opt.match.tolerance_db;

    SendSolution sends;
    if (!solve_layer_sends(excerpt, cur, target, opt.solve, sends, cancelled, error)) return false;
    if (cancelled) return true;
    p.layers = sends.layers;

    MatchOutcome match;
    MatchSettings ms = opt.match;
    const std::vector<double> dev = bins_from_curve(asked_wide.hz, dev_mut, excerpt.rate);
    ms.mud_limit_db = target.mud_index_db + 0.9;  // the contract allows +1
    ms.harsh_limit_db = target.harsh_index_db + 0.9;
    if (!run_match(excerpt, p.layers, dev, ms, match, cancelled, error)) return false;
    if (cancelled) return true;
    out.gain = match.gain;
    out.phase = opt.match.phase;
    out.clamped_bins = match.clamped;
    out.capped = match.capped;
    out.floor_runs = merge_runs(match.floor_runs, wide_floor_runs(target_wide));

    SignalMeasure after;
    FineCurve after_fine;
    if (!measure_signal(match.result, after, error) || !measure_fine(match.result, false, after_fine, error)) return false;
    after_fine = smooth_curve(after_fine);
    p.predicted.measure = with_curve(after.m, after_fine);
    p.predicted.loudness_delta_lu = after.lufs - cur.lufs;
    p.predicted.low_mono_correlation = after.low_mono_correlation;
    p.predicted.iterations = static_cast<unsigned>(match.passes);
    p.predicted.stop = match.stop;

    // The bell chain: a preview of the curve (the filter is what is rendered).
    const std::vector<double> want = fine_from_bins(match.gain.gain_db, bounce.rate);
    FineCurve live_all = target_fine;
    live_all.live.assign(want.size(), 1);
    const FineEq eq = fit_fine_eq(want, kFineMaxBells, std::min(kFineAimDb, 0.7 * opt.match.tolerance_db), &live_all.live);
    p.corrective_eq = eq.bells;
    FineCurve gain_curve;
    gain_curve.db = want;
    p.match_gain = to_api_curve(gain_curve);

    if (match.stop == api::RebuildStop::WithinTolerance && !api::rebuild_within_tolerance(p, out.verdict)) {
        // The loop's own metric is met but the contract's check is not (mud, harsh, mono or the 1/96 points).
        p.predicted.stop = api::RebuildStop::PrecisionExhausted;
        p.notes.push_back("the match is within tolerance by the loop's measure but not by the proposal's: " + out.verdict);
    } else if (match.stop != api::RebuildStop::WithinTolerance) {
        api::rebuild_within_tolerance(p, out.verdict);
        p.notes.push_back("the match stopped before every point was within " + std::to_string(opt.match.tolerance_db).substr(0, 4) +
                          " dB: " + out.verdict);
    }
    // What the source cannot give, in the proposal itself (the sidecar lists every line).
    add_limit_notes(out.capped, out.floor_runs, p.notes);
    if (p.notes.size() > api::kMaxRebuildNotes) p.notes.resize(api::kMaxRebuildNotes);

    if (!filter_stereo(match.gain, opt.match.phase, bounce, out.matched, error)) return false;
    return true;
}

}  // namespace sonora::analyze::guitar_rebuild

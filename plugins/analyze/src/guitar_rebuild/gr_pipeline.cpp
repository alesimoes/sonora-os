// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_pipeline.h"

#include <algorithm>
#include <cmath>

#include "gr_curves.h"
#include "gr_reference.h"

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
    FineCurve ref_fine, cur_fine;
    if (!measure_reference(isolated, ref, error) || !measure_signal(excerpt, cur, error) ||
        !measure_fine(isolated, true, ref_fine, error) || !measure_fine(excerpt, false, cur_fine, error))
        return false;
    ref_fine = smooth_curve(ref_fine);
    cur_fine = smooth_curve(cur_fine);

    api::RebuildProposal& p = out.proposal;
    p = api::RebuildProposal{};
    if (opt.isolate == IsolateMode::Hpss)
        p.notes.push_back("the reference guitars were isolated with a harmonic/percussive split: an approximation in a dense mix");
    else if (opt.isolate == IsolateMode::None)
        p.notes.push_back("the reference was measured as it is, without isolating the guitars");
    const api::RebuildMeasure target = target_from_reference(ref, cur, p.notes);
    const FineCurve target_fine = fine_target(ref_fine, cur_fine);
    p.current = with_curve(cur.m, cur_fine);
    // The target curve is what the filter is asked for: the deviation, brought in
    // over 90-130 Hz (a step at 150 Hz is one no filter can follow), on the guitar.
    const std::vector<double> dev = fine_deviation(target_fine, cur_fine);
    FineCurve asked = cur_fine;
    for (std::size_t i = 0; i < dev.size(); ++i) asked.db[i] += dev[i];
    p.target = with_curve(target, at_loudness_of(asked, cur_fine));
    p.tolerance_db = opt.match.tolerance_db;

    SendSolution sends;
    if (!solve_layer_sends(excerpt, cur, target, opt.solve, sends, cancelled, error)) return false;
    if (cancelled) return true;
    p.layers = sends.layers;

    MatchOutcome match;
    MatchSettings ms = opt.match;
    ms.mud_limit_db = target.mud_index_db + 0.9;  // the contract allows +1
    ms.harsh_limit_db = target.harsh_index_db + 0.9;
    if (!run_match(excerpt, p.layers, dev, ms, match, cancelled, error)) return false;
    if (cancelled) return true;
    out.gain = match.gain;
    out.phase = opt.match.phase;
    out.clamped_bins = match.clamped;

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
    if (p.notes.size() > api::kMaxRebuildNotes) p.notes.resize(api::kMaxRebuildNotes);

    if (!filter_stereo(match.gain, opt.match.phase, bounce, out.matched, error)) return false;
    return true;
}

}  // namespace sonora::analyze::guitar_rebuild

// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_pipeline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "master_analyser.h"
#include "master_curve.h"
#include "master_excerpt.h"
#include "master_rules_seed.h"
#include "master_space.h"

namespace sonora::analyze::master {
namespace {

struct Verified {
    ChainProposal chain;
    MasterDiagnosis after;
    MasterCost cost;
};

class Verifier {
public:
    Verifier(const StereoBuffer& song, const Excerpt& ex, const MasterRunOptions& opt, const MasterDiagnosis& before,
             MasterRenderer& renderer, MasterMeasurer& measurer)
        : song_(song), ex_(ex), opt_(opt), before_(before), renderer_(renderer), measurer_(measurer) {}

    // The whole song through `chain`, measured, plus the quiet excerpt's gain
    // reduction on its own.
    bool verify(const ChainProposal& chain, Verified& v, std::string& error) {
        StereoBuffer out;
        v = Verified{};
        v.chain = chain;
        v.chain.residuals.clear();
        if (!renderer_.render(chain, song_, out, v.cost.gr_peak_db, v.cost.gr_average_db, error) ||
            !measurer_.measure(out, opt_.curve, v.after, error))
            return false;
        if (ex_.has_quiet) {
            StereoBuffer q;
            double peak = 0.0, avg = 0.0;
            if (!renderer_.render(chain, ex_.quiet, q, peak, avg, error)) return false;
            v.after.quiet_gr_db = peak;
        }
        v.cost.crest_before_db = before_.crest_db;
        v.cost.crest_after_db = v.after.crest_db;
        v.cost.lra_before_lu = before_.loudness_range_lu;
        v.cost.lra_after_lu = v.after.loudness_range_lu;
        v.cost.destination_lufs = kServiceLufs;
        v.cost.turn_down_db = turn_down_at(opt_.target.lufs, kServiceLufs);
        return true;
    }

    double lufs_error(const Verified& v) const { return std::fabs(v.after.integrated_lufs - opt_.target.lufs); }
    bool crest_ok(const Verified& v, const MasterTolerances& tol) const {
        return crest_loss_db(v.cost) <= tol.crest_loss_db;
    }

private:
    const StereoBuffer& song_;
    const Excerpt& ex_;
    const MasterRunOptions& opt_;
    const MasterDiagnosis& before_;
    MasterRenderer& renderer_;
    MasterMeasurer& measurer_;
};

// Crest first (a hard limit), then one bounded loudness correction.
bool settle(Verifier& ver, const MasterTolerances& tol, const LoudnessTarget& target, Verified& v,
            std::string& error) {
    for (int i = 0; i < kCrestBackoffSteps && !ver.crest_ok(v, tol); ++i) {
        Verified lower;
        if (!ver.verify(with_gain_delta(v.chain, -1.0), lower, error)) return false;
        v = std::move(lower);
    }
    if (ver.lufs_error(v) > tol.lufs_lu && ver.crest_ok(v, tol)) {
        const double fix = std::max(-kMasterVerifyGainFixDb,
                                    std::min(kMasterVerifyGainFixDb, target.lufs - v.after.integrated_lufs));
        Verified fixed;
        if (!ver.verify(with_gain_delta(v.chain, fix), fixed, error)) return false;
        if (ver.crest_ok(fixed, tol) && ver.lufs_error(fixed) < ver.lufs_error(v)) v = std::move(fixed);
    }
    return true;
}

bool fix_in_mix_reason(const MasterDiagnosis& before, std::string& reason) {
    if (needs_fix_in_mix(before, reason)) return true;
    if (before.plr_db < kDensePlrDb) {
        char buf[160];
        std::snprintf(buf, sizeof buf,
                      "the mix is already dense (peak to loudness %.1f dB): there is no dynamics left to trade for loudness",
                      before.plr_db);
        reason = buf;
        return true;
    }
    return false;
}

}  // namespace

bool run_master(const StereoBuffer& song, const MasterRunOptions& options, MasterRenderer& renderer,
                MasterMeasurer& measurer, MasterSearcher& searcher, SearchProgress& progress, MasterReport& report,
                bool& cancelled, std::string& error) {
    cancelled = false;
    std::string why;
    if (!loudness_target_valid(options.target, why)) {
        error = why;
        return false;
    }
    MasterRunOptions opt = options;  // the curve is adapted to this mix's low end below
    const MasterTolerances tol = tolerances_for(opt.target);
    MasterReport r;
    r.target = opt.target;
    r.curve = opt.curve.source;
    r.low_end = opt.low_end;
    ExtraMeasures extras;
    if (!measurer.measure(song, opt.curve, r.before, error) || !measure_extras(song, extras, error)) return false;
    set_low_end(opt.low_end, opt.curve, r.before);
    r.fix_in_mix = fix_in_mix_reason(r.before, r.fix_in_mix_reason);
    std::string other;
    r.dense_mix = r.fix_in_mix && r.before.plr_db < kDensePlrDb && !needs_fix_in_mix(r.before, other);

    Excerpt ex;
    if (!pick_excerpt(song, opt.loud_excerpt_s, opt.quiet_excerpt_s, ex, error)) return false;
    MasterSearchRequest req;
    req.target = opt.target;
    req.curve = opt.curve;
    req.tolerances = tol;
    req.keep_low_end = opt.low_end != MasterLowEnd::Curve;
    req.excerpt = ex.loud;
    req.quiet = ex.quiet;
    req.input = r.before;
    req.seed = build_seed({r.before, extras, opt.target});
    // ADR-0046's table as the other first guess; a mix the rule pass cannot
    // read leaves the analytic seed alone.
    std::string rules_why;
    if (opt.rules && !build_rules_seed(song, *opt.rules, req.seed, opt.target, req.alt_seed, rules_why))
        req.alt_seed = ChainProposal{};
    req.budget = opt.budget;
    req.rng_seed = opt.rng_seed;
    MasterSearchResult found;
    if (!searcher.search(req, renderer, measurer, progress, found, error)) return false;
    if (found.cancelled) {
        cancelled = true;
        return true;
    }

    Verifier ver(song, ex, opt, r.before, renderer, measurer);
    Verified v;
    if (!ver.verify(prune_neutral(found.proposal), v, error) || !settle(ver, tol, opt.target, v, error)) return false;

    r.after = v.after;
    r.cost = v.cost;
    r.proposal = v.chain;
    r.proposal.residuals = master_residuals(opt.target, tol, r.before, r.after, r.cost);
    r.matched_ab_gain_db = -std::fabs(r.after.integrated_lufs - r.before.integrated_lufs);
    r.evaluations = found.evaluations;
    r.stopped_at_budget = found.stopped_at_budget;
    r.seed_used = found.seed_used;
    annotate_residuals(r, tol);
    report = std::move(r);
    return true;
}

}  // namespace sonora::analyze::master

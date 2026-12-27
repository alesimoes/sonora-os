// SPDX-License-Identifier: GPL-3.0-or-later
//
// The report `sonora-analyze master` writes (ADR-0318 §4) and the Master
// Assistant window reads: the target, the diagnosis before and after the
// proposed chain, the chain itself (an ADR-0309 ChainProposal restricted to
// eq | multiband | imager | mastering, every step on the Master strip), one
// verdict per measure, the dynamics cost, and the static gain that makes
// the A/B loudness-matched. Settings and figures, never audio. Offline only.
#pragma once

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/master_diagnosis.h"
#include "sonora/analyze/master_target.h"

namespace sonora::analyze {

constexpr int kMasterReportSchema = 1;

// The plugins a master chain may hold, in the order the chain uses them.
inline const std::vector<std::string>& master_plugins() {
    static const std::vector<std::string> k = {"eq", "multiband", "imager", "mastering"};
    return k;
}

// What the chain costs in dynamics (ADR-0318 §1 step 5). `turn_down_db` is
// what a destination that normalises to `destination_lufs` takes back
// (target minus destination, 0 when not louder): the crest paid for nothing.
struct MasterCost {
    double gr_peak_db = 0.0;
    double gr_average_db = 0.0;
    double crest_before_db = 0.0;
    double crest_after_db = 0.0;
    double lra_before_lu = 0.0;
    double lra_after_lu = 0.0;
    double destination_lufs = -14.0;
    double turn_down_db = 0.0;
};

inline double crest_loss_db(const MasterCost& c) noexcept { return c.crest_before_db - c.crest_after_db; }

inline double turn_down_at(double target_lufs, double destination_lufs) noexcept {
    return target_lufs > destination_lufs ? target_lufs - destination_lufs : 0.0;
}

struct MasterReport {
    LoudnessTarget target;
    CurveSource curve = CurveSource::Sonora;
    // What the chain was asked to do with the low end. Optional in the JSON,
    // written when it is not "curve".
    MasterLowEnd low_end = MasterLowEnd::Curve;
    MasterDiagnosis before;
    MasterDiagnosis after;
    // Steps on the Master (StepTarget::Track = the strip the window serves);
    // residuals are the measures (family "master", value "integrated_lufs",
    // "true_peak", "band_core", "band_edge", "band_rms", "crest_loss",
    // "quiet_gr", "correlation", "mono_loss").
    ChainProposal proposal;
    MasterCost cost;
    // Applied to the louder side of the A/B; negative turns B down.
    double matched_ab_gain_db = 0.0;
    bool fix_in_mix = false;
    std::string fix_in_mix_reason;
    // The mix is "fix in the mix" for density alone (PLR under 8 dB, ADR-0046),
    // nothing else is wrong with it: the planner may still apply a chain that
    // only lowers the level (ADR-0318 §8). Optional in the JSON (PR-D).
    bool dense_mix = false;
    // Which first guess the search started from, "analytic" or "rules"
    // (ADR-0046's table); empty when it was not recorded. Optional in the JSON.
    std::string seed_used;
    int evaluations = 0;
    bool stopped_at_budget = false;
};

// Only Master-strip steps from the allow-list; a red verdict on the crest
// is never paired with a target that was hit by ignoring it (the searcher's
// job; here only the shape is checked).
inline bool master_report_valid(const MasterReport& r, std::string& error) {
    if (!loudness_target_valid(r.target, error) || !proposal_valid(r.proposal, master_plugins(), error)) return false;
    for (const auto& s : r.proposal.steps)
        if (s.target != StepTarget::Track || s.send_db) {
            error = "master report: every step goes on the Master strip";
            return false;
        }
    if (!std::isfinite(r.matched_ab_gain_db) || r.evaluations < 0 || (r.fix_in_mix && r.fix_in_mix_reason.empty())) {
        error = "master report: bad A/B gain, evaluation count or fix-in-mix reason";
        return false;
    }
    return true;
}

namespace master_detail {

inline json::Value cost_json(const MasterCost& c) {
    using tonematch_json::num;
    json::Value o = json::Value::object();
    o.set("gr_peak_db", num(c.gr_peak_db));
    o.set("gr_average_db", num(c.gr_average_db));
    o.set("crest_before_db", num(c.crest_before_db));
    o.set("crest_after_db", num(c.crest_after_db));
    o.set("lra_before_lu", num(c.lra_before_lu));
    o.set("lra_after_lu", num(c.lra_after_lu));
    o.set("destination_lufs", num(c.destination_lufs));
    o.set("turn_down_db", num(c.turn_down_db));
    return o;
}

inline bool read_cost(const json::Value& o, MasterCost& c, std::string& error) {
    namespace tj = tonematch_json;
    constexpr const char* kDoc = "master cost";
    return tj::keys_ok(o,
                       {"gr_peak_db", "gr_average_db", "crest_before_db", "crest_after_db", "lra_before_lu",
                        "lra_after_lu", "destination_lufs", "turn_down_db"},
                       {"gr_peak_db", "gr_average_db", "crest_before_db", "crest_after_db", "lra_before_lu",
                        "lra_after_lu", "destination_lufs", "turn_down_db"},
                       kDoc, error) &&
           tj::read_double(o, "gr_peak_db", c.gr_peak_db, kDoc, error) &&
           tj::read_double(o, "gr_average_db", c.gr_average_db, kDoc, error) &&
           tj::read_double(o, "crest_before_db", c.crest_before_db, kDoc, error) &&
           tj::read_double(o, "crest_after_db", c.crest_after_db, kDoc, error) &&
           tj::read_double(o, "lra_before_lu", c.lra_before_lu, kDoc, error) &&
           tj::read_double(o, "lra_after_lu", c.lra_after_lu, kDoc, error) &&
           tj::read_double(o, "destination_lufs", c.destination_lufs, kDoc, error) &&
           tj::read_double(o, "turn_down_db", c.turn_down_db, kDoc, error);
}

}  // namespace master_detail

inline bool master_report_to_json(const MasterReport& r, std::string& out, std::string& error) {
    if (!master_report_valid(r, error)) return false;
    json::Value o = json::Value::object();
    o.set("schema", json::Value::integer(kMasterReportSchema));
    o.set("target", loudness_target_json(r.target));
    o.set("curve", json::Value::string(r.curve == CurveSource::Sonora ? "sonora" : "reference"));
    o.set("before", master_diagnosis_json(r.before));
    o.set("after", master_diagnosis_json(r.after));
    o.set("proposal", chain_proposal_json(r.proposal));
    o.set("cost", master_detail::cost_json(r.cost));
    o.set("matched_ab_gain_db", tonematch_json::num(r.matched_ab_gain_db));
    o.set("fix_in_mix", json::Value::boolean(r.fix_in_mix));
    o.set("fix_in_mix_reason", json::Value::string(r.fix_in_mix_reason));
    o.set("evaluations", json::Value::integer(r.evaluations));
    o.set("stopped_at_budget", json::Value::boolean(r.stopped_at_budget));
    if (r.low_end != MasterLowEnd::Curve) o.set("low_end", json::Value::string(master_low_end_name(r.low_end)));
    if (r.dense_mix) o.set("dense_mix", json::Value::boolean(true));
    if (!r.seed_used.empty()) o.set("seed", json::Value::string(r.seed_used));
    return json::write(o, out, error);
}

inline bool parse_master_report(std::string_view text, MasterReport& out, std::string& error) {
    namespace tj = tonematch_json;
    constexpr const char* kDoc = "master report";
    json::Value root;
    if (!tj::parse_root(text, root, kDoc, error)) return false;
    static const auto keys = {"schema", "target", "curve", "before", "after", "proposal", "cost",
                              "matched_ab_gain_db", "fix_in_mix", "fix_in_mix_reason", "evaluations",
                              "stopped_at_budget"};
    std::int64_t schema = 0, evaluations = 0;
    std::string curve;
    MasterReport r;
    if (!tj::keys_ok(root, {"schema", "target", "curve", "before", "after", "proposal", "cost", "matched_ab_gain_db",
                            "fix_in_mix", "fix_in_mix_reason", "evaluations", "stopped_at_budget", "dense_mix", "seed",
                            "low_end"},
                     keys, kDoc, error) ||
        !tj::read_int(root, "schema", schema, kDoc, error))
        return false;
    // Optional since PR-D: a report without them reads as before.
    if ((root.find("dense_mix") && !tj::read_bool(root, "dense_mix", r.dense_mix, kDoc, error)) ||
        (root.find("seed") && !tj::read_string(root, "seed", r.seed_used, kDoc, error)))
        return false;
    std::string low_end;
    if (root.find("low_end") &&
        (!tj::read_string(root, "low_end", low_end, kDoc, error) || !parse_master_low_end(low_end, r.low_end))) {
        if (error.empty()) error = "master report: unknown low end '" + low_end + "'";
        return false;
    }
    if (schema != kMasterReportSchema) {
        error = "master report: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    if (!parse_loudness_target(*root.find("target"), r.target, error) ||
        !tj::read_string(root, "curve", curve, kDoc, error) ||
        !parse_master_diagnosis(*root.find("before"), r.before, error) ||
        !parse_master_diagnosis(*root.find("after"), r.after, error) ||
        !parse_chain_proposal(*root.find("proposal"), master_plugins(), r.proposal, error) ||
        !master_detail::read_cost(*root.find("cost"), r.cost, error) ||
        !tj::read_double(root, "matched_ab_gain_db", r.matched_ab_gain_db, kDoc, error) ||
        !tj::read_bool(root, "fix_in_mix", r.fix_in_mix, kDoc, error) ||
        !tj::read_string(root, "fix_in_mix_reason", r.fix_in_mix_reason, kDoc, error) ||
        !tj::read_int(root, "evaluations", evaluations, kDoc, error) ||
        !tj::read_bool(root, "stopped_at_budget", r.stopped_at_budget, kDoc, error))
        return false;
    if (curve == "sonora") {
        r.curve = CurveSource::Sonora;
    } else if (curve == "reference") {
        r.curve = CurveSource::Reference;
    } else {
        error = "master report: unknown curve '" + curve + "'";
        return false;
    }
    if (evaluations < 0 || evaluations > 1000000) {
        error = "master report: 'evaluations' out of range";
        return false;
    }
    r.evaluations = static_cast<int>(evaluations);
    if (!master_report_valid(r, error)) return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze

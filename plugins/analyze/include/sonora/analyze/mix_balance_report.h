// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `sonora-analyze mixbalance` report (ADR-0315 §5):
//
//   sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto]
//                 [--reference ref.wav] [--region S:E] [--out p.json]
//
// Exit codes as ADR-0046: 0 report written (amber/red verdicts included),
// 1 the pass failed, 2 usage, 130 cancelled. The UI spawns it like
// `ui/beat` and reads this JSON; no protocol or session-format change.
// Offline only; allocates.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "sonora/analyze/mix_balance_features.h"
#include "sonora/analyze/mix_balance_proposal.h"
#include "sonora/analyze/mix_balance_target.h"

namespace sonora::analyze {

constexpr int kMixBalanceReportSchema = 1;

struct MixBalanceReport {
    // The resolved genre, or "reference" in reference mode.
    std::string target = "flat";
    bool target_provisional = true;
    std::string reference;  // reference mode only
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    int evaluations = 0;
    bool stopped_at_budget = false;
    std::string message;    // "mix already within tolerance", "role model not installed, using rules"...
    MixFeatures before;
    MixFeatures after;
    MixBalanceProposal proposal;
};

inline json::Value mix_balance_report_json(const MixBalanceReport& r) {
    using json::Value;
    using tonematch_json::num;
    Value root = Value::object();
    root.set("pass", Value::string("mixbalance"));
    root.set("schema", Value::integer(kMixBalanceReportSchema));
    root.set("target", Value::string(r.target));
    root.set("target_provisional", Value::boolean(r.target_provisional));
    root.set("reference", Value::string(r.reference));
    root.set("region_start_s", num(r.region_start_s));
    root.set("region_end_s", num(r.region_end_s));
    root.set("evaluations", Value::integer(r.evaluations));
    root.set("stopped_at_budget", Value::boolean(r.stopped_at_budget));
    root.set("message", Value::string(r.message));
    root.set("before", mix_features_json(r.before));
    root.set("after", mix_features_json(r.after));
    root.set("proposal", mix_balance_proposal_json(r.proposal));
    return root;
}

inline bool write_mix_balance_report(const MixBalanceReport& r, std::string& out, std::string& error) {
    return json::write(mix_balance_report_json(r), out, error);
}

// Strict: unknown or missing keys, another pass, a target that is neither
// a genre nor "reference" (a reference target names its file), a region
// that runs backwards, or an invalid proposal against `lim` is refused.
inline bool parse_mix_balance_report(std::string_view text, const MixLimits& lim, MixBalanceReport& out,
                                     std::string& error) {
    namespace tj = tonematch_json;
    constexpr const char* kDoc = "mixbalance report";
    json::Value root;
    std::string pass;
    std::int64_t schema = 0, evaluations = 0;
    MixBalanceReport r;
    if (!tj::parse_root(text, root, kDoc, error) ||
        !tj::keys_ok(root,
                     {"pass", "schema", "target", "target_provisional", "reference", "region_start_s",
                      "region_end_s", "evaluations", "stopped_at_budget", "message", "before", "after", "proposal"},
                     {"pass", "schema", "target", "target_provisional", "reference", "region_start_s",
                      "region_end_s", "evaluations", "stopped_at_budget", "message", "before", "after", "proposal"},
                     kDoc, error) ||
        !tj::read_string(root, "pass", pass, kDoc, error) || !tj::read_int(root, "schema", schema, kDoc, error) ||
        !tj::read_string(root, "target", r.target, kDoc, error) ||
        !tj::read_bool(root, "target_provisional", r.target_provisional, kDoc, error) ||
        !tj::read_string(root, "reference", r.reference, kDoc, error) ||
        !tj::read_double(root, "region_start_s", r.region_start_s, kDoc, error) ||
        !tj::read_double(root, "region_end_s", r.region_end_s, kDoc, error) ||
        !tj::read_int(root, "evaluations", evaluations, kDoc, error) ||
        !tj::read_bool(root, "stopped_at_budget", r.stopped_at_budget, kDoc, error) ||
        !tj::read_string(root, "message", r.message, kDoc, error))
        return false;
    if (pass != "mixbalance" || schema != kMixBalanceReportSchema) {
        error = "mixbalance report: not a schema-1 mixbalance report";
        return false;
    }
    MixGenre g;
    const bool is_reference = r.target == "reference";
    if ((!is_reference && (!parse_mix_genre(r.target, g) || g == MixGenre::Auto)) ||
        is_reference == r.reference.empty()) {
        error = "mixbalance report: target '" + r.target + "' and reference disagree";
        return false;
    }
    if (r.region_start_s < 0.0 || r.region_end_s < r.region_start_s || evaluations < 0 ||
        evaluations > 1000000000) {
        error = "mixbalance report: region or evaluations out of range";
        return false;
    }
    r.evaluations = static_cast<int>(evaluations);
    if (!parse_mix_features(*root.find("before"), r.before, error) ||
        !parse_mix_features(*root.find("after"), r.after, error) ||
        !parse_mix_balance_proposal(*root.find("proposal"), lim, r.proposal, error))
        return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze

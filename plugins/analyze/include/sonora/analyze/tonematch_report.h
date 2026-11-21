// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `sonora-analyze tonematch` report (ADR-0309 §5): what the UI reads
// after spawning the pass, like ui/beat does. Settings and measures only;
// the reference's file name is echoed verbatim, never parsed or matched
// against any list (ADR-0011 §5).
//
//   sonora-analyze tonematch <ref.wav> --region S:E --di di.wav
//                  [--class guitar|kick|snare] [--isolate none|hpss|ml]
//                  [--out report.json]
//
// Exit codes as ADR-0046: 0 report written (red verdicts included), 1 the
// pass failed (message on stderr: "ml stem model not installed", a class
// not available yet), 2 usage, 130 cancelled. Offline only; allocates.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/analyze/warm_start_report.h"

namespace sonora::analyze {

constexpr int kTonematchReportSchema = 1;
// The reference region the operator marks (ADR-0309 §1).
constexpr double kTonematchRegionMinS = 5.0;
constexpr double kTonematchRegionMaxS = 30.0;
// The message a report carries when no amp capture is installed.
constexpr const char* kNoCapturesMessage = "no captures installed";

enum class IsolateMode { None, Hpss, Ml };

inline const char* isolate_mode_name(IsolateMode m) noexcept {
    switch (m) {
    case IsolateMode::None: return "none";
    case IsolateMode::Hpss: return "hpss";
    case IsolateMode::Ml: return "ml";
    }
    return "none";
}

inline bool parse_isolate_mode(std::string_view s, IsolateMode& out) noexcept {
    for (IsolateMode m : {IsolateMode::None, IsolateMode::Hpss, IsolateMode::Ml})
        if (s == isolate_mode_name(m)) {
            out = m;
            return true;
        }
    return false;
}

struct TonematchReport {
    InstrumentClass cls = InstrumentClass::Guitar;
    std::string reference;  // the file name as given, verbatim
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    IsolateMode isolate = IsolateMode::Hpss;
    bool captures_installed = false;
    int evaluations = 0;
    int budget = 0;
    bool stopped_at_budget = false;
    int hits_used = 0;  // drum classes (ADR-0311); 0 for guitar
    std::string message;  // e.g. kNoCapturesMessage; empty when none
    FeatureSet reference_features;
    FeatureSet result_features;
    ChainProposal proposal;
    // ADR-0310 §6: absent when the pass was not asked about a warm start.
    std::optional<WarmStartReport> warm_start;
};

inline bool tonematch_report_to_json(const TonematchReport& r, std::string& out, std::string& error) {
    using json::Value;
    using tonematch_json::num;
    if (!(r.region_end_s > r.region_start_s) || r.region_start_s < 0.0 || r.evaluations < 0 || r.budget < 0 ||
        r.hits_used < 0) {
        error = "tonematch report: invalid region or counts, not written";
        return false;
    }
    Value root = Value::object();
    root.set("pass", Value::string("tonematch"));
    root.set("schema", Value::integer(kTonematchReportSchema));
    root.set("class", Value::string(instrument_class_name(r.cls)));
    root.set("reference", Value::string(r.reference));
    root.set("region_start_s", num(r.region_start_s));
    root.set("region_end_s", num(r.region_end_s));
    root.set("isolate", Value::string(isolate_mode_name(r.isolate)));
    root.set("captures_installed", Value::boolean(r.captures_installed));
    root.set("evaluations", Value::integer(r.evaluations));
    root.set("budget", Value::integer(r.budget));
    root.set("stopped_at_budget", Value::boolean(r.stopped_at_budget));
    root.set("hits_used", Value::integer(r.hits_used));
    root.set("message", Value::string(r.message));
    root.set("reference_features", feature_set_json(r.reference_features));
    root.set("result_features", feature_set_json(r.result_features));
    root.set("proposal", chain_proposal_json(r.proposal));
    if (r.warm_start) root.set("warm_start", warm_start_report_json(*r.warm_start));
    return json::write(root, out, error);
}

namespace report_detail {

inline bool read_count(const json::Value& root, const char* key, int& out, std::string& error) {
    std::int64_t v = 0;
    if (!tonematch_json::read_int(root, key, v, "tonematch report", error)) return false;
    if (v < 0 || v > 1000000000) {
        error = std::string("tonematch report: '") + key + "' out of range";
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

}  // namespace report_detail

// Strict: every key present and typed, no unknown key, schema exact, the
// class's profile allows every proposal step (a class without a profile yet
// is refused), region well-formed.
inline bool parse_tonematch_report(std::string_view text, TonematchReport& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "tonematch report";
    json::Value root;
    if (!tj::parse_root(text, root, doc, error)) return false;
    static const auto keys = {"pass",       "schema",     "class",   "reference", "region_start_s",
                              "region_end_s", "isolate",  "captures_installed", "evaluations", "budget",
                              "stopped_at_budget", "hits_used", "message", "reference_features",
                              "result_features", "proposal"};
    static const auto optional_keys = {"pass",       "schema",     "class",   "reference", "region_start_s",
                                       "region_end_s", "isolate",  "captures_installed", "evaluations", "budget",
                                       "stopped_at_budget", "hits_used", "message", "reference_features",
                                       "result_features", "proposal", "warm_start"};
    if (!tj::keys_ok(root, optional_keys, keys, doc, error)) return false;
    std::int64_t schema = 0;
    std::string pass, cls, isolate;
    TonematchReport r;
    if (!tj::read_int(root, "schema", schema, doc, error) || !tj::read_string(root, "pass", pass, doc, error) ||
        !tj::read_string(root, "class", cls, doc, error) || !tj::read_string(root, "isolate", isolate, doc, error) ||
        !tj::read_string(root, "reference", r.reference, doc, error) ||
        !tj::read_string(root, "message", r.message, doc, error) ||
        !tj::read_double(root, "region_start_s", r.region_start_s, doc, error) ||
        !tj::read_double(root, "region_end_s", r.region_end_s, doc, error) ||
        !tj::read_bool(root, "captures_installed", r.captures_installed, doc, error) ||
        !tj::read_bool(root, "stopped_at_budget", r.stopped_at_budget, doc, error) ||
        !report_detail::read_count(root, "evaluations", r.evaluations, error) ||
        !report_detail::read_count(root, "budget", r.budget, error) ||
        !report_detail::read_count(root, "hits_used", r.hits_used, error))
        return false;
    if (schema != kTonematchReportSchema || pass != "tonematch") {
        error = "tonematch report: not a tonematch report of schema " + std::to_string(kTonematchReportSchema);
        return false;
    }
    if (!parse_instrument_class(cls, r.cls) || !parse_isolate_mode(isolate, r.isolate)) {
        error = "tonematch report: unknown class or isolate mode";
        return false;
    }
    if (!(r.region_end_s > r.region_start_s) || r.region_start_s < 0.0) {
        error = "tonematch report: region end is not after its start";
        return false;
    }
    InstrumentProfile profile;
    if (!instrument_profile(r.cls, profile, error)) return false;
    if (!parse_feature_set(*root.find("reference_features"), r.reference_features, error) ||
        !parse_feature_set(*root.find("result_features"), r.result_features, error) ||
        !parse_chain_proposal(*root.find("proposal"), profile.chain_template, r.proposal, error))
        return false;
    if (const json::Value* w = root.find("warm_start")) {
        WarmStartReport ws;
        if (!parse_warm_start_report(*w, ws, error)) return false;
        r.warm_start = std::move(ws);
    }
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze

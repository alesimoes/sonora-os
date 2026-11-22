// SPDX-License-Identifier: GPL-3.0-or-later
//
// The report's `warm_start` field (ADR-0310 §6): which model started the
// search, or that none did and why, and what the query cost. The reason is
// the same text as the `warm_start: none (<reason>)` line, so the JSON and
// the console say one thing. It is optional in a tonematch report: an older
// report has no such key and still parses.
//
//   "warm_start": {"model_id": "name/1" | null, "reason": "used" | "<why not>",
//                  "query_ms": 3.2 | null, "evaluations_saved_estimate": null}
//
// `evaluations_saved_estimate` stays null: the saving is measured by the
// gate (training/predictor), never guessed per run.
// Offline only; allocates.
#pragma once

#include <string>

#include "sonora/analyze/param_predictor.h"
#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

struct WarmStartReport {
    WarmStartOutcome outcome;
    double query_ms = -1.0;  // < 0: no query ran (off, no model...)
};

// Implemented by a predictor that times its query, so the pipeline can put
// the figure in the report without the ParamPredictor seam growing.
class QueryTimed {
public:
    virtual ~QueryTimed() = default;
    virtual double last_query_ms() const = 0;
};

inline json::Value warm_start_report_json(const WarmStartReport& r) {
    using json::Value;
    Value o = Value::object();
    o.set("model_id", r.outcome.used ? Value::string(r.outcome.model_id) : Value::null());
    o.set("reason", Value::string(r.outcome.used ? "used" : r.outcome.reason));
    o.set("query_ms", r.query_ms >= 0.0 ? tonematch_json::num(r.query_ms) : Value::null());
    o.set("evaluations_saved_estimate", Value::null());
    return o;
}

inline bool parse_warm_start_report(const json::Value& v, WarmStartReport& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "warm_start";
    const auto keys = {"model_id", "reason", "query_ms", "evaluations_saved_estimate"};
    if (!tj::keys_ok(v, keys, keys, doc, error)) return false;
    WarmStartReport r;
    std::string reason;
    if (!tj::read_string(v, "reason", reason, doc, error)) return false;
    const json::Value* id = v.find("model_id");
    const json::Value* ms = v.find("query_ms");
    if (!id->is_null() && !id->is_string()) return error = "warm_start: 'model_id' is not a string or null", false;
    if (!v.find("evaluations_saved_estimate")->is_null())
        return error = "warm_start: 'evaluations_saved_estimate' must be null", false;
    if (!ms->is_null() && !tj::read_double(v, "query_ms", r.query_ms, doc, error)) return false;
    r.outcome.used = id->is_string();
    if (r.outcome.used) r.outcome.model_id = id->text();
    else r.outcome.reason = reason;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze

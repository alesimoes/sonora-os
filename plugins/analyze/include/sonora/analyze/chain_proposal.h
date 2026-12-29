// SPDX-License-Identifier: GPL-3.0-or-later
//
// A chain proposal (ADR-0309 §4): ordinary native inserts with visible
// values, which the UI turns into existing insert/parameter operations as
// one undo step (ADR-0011 §4.1). Settings, never audio; nothing hidden.
//
// Generic over the passes that reuse it: a step's plugin must be in the
// caller's allow-list (an InstrumentProfile's chain template for tonematch;
// Vocal Glue passes its own list), and a step may target the track the
// window was opened on (default), a new aux, or a named bus, so a pass that
// places a reverb on an aux needs no second proposal type.
// Offline only; allocates.
#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kChainProposalSchema = 1;

enum class StepTarget { Track, NewAux, Bus };

inline const char* step_target_name(StepTarget t) noexcept {
    switch (t) {
    case StepTarget::Track: return "track";
    case StepTarget::NewAux: return "new_aux";
    case StepTarget::Bus: return "bus";
    }
    return "track";
}

inline bool parse_step_target(std::string_view s, StepTarget& out) noexcept {
    for (StepTarget t : {StepTarget::Track, StepTarget::NewAux, StepTarget::Bus})
        if (s == step_target_name(t)) {
            out = t;
            return true;
        }
    return false;
}

struct ProposalParam {
    std::string id;  // the plugin's stable parameter id
    double value = 0.0;
};

struct ProposalStep {
    StepTarget target = StepTarget::Track;
    // Bus: the bus id (required). NewAux: a label shared by the steps that
    // go on the same new aux (optional). Track: empty.
    std::string target_id;
    std::string plugin_id;
    std::vector<ProposalParam> params;
    std::string capture_id;       // amp only; empty = none
    std::string ir_id;            // a cabinet step (below) or cab; empty = none
    std::optional<double> send_db;  // NewAux/Bus: the send level from the track
};

// Green: distance <= tolerance. Amber: <= 2x. Red: beyond (ADR-0309 §2).
enum class Verdict { Green, Amber, Red };

inline const char* verdict_name(Verdict v) noexcept {
    switch (v) {
    case Verdict::Green: return "green";
    case Verdict::Amber: return "amber";
    case Verdict::Red: return "red";
    }
    return "red";
}

inline Verdict verdict_for(double distance, double tolerance) noexcept {
    if (!std::isfinite(distance) || !(tolerance > 0.0)) return Verdict::Red;
    if (distance <= tolerance) return Verdict::Green;
    return distance <= 2.0 * tolerance ? Verdict::Amber : Verdict::Red;
}

// One tolerance row's outcome. `note` is the honest residual line when not
// green ("residual beyond reach of the chain", "no installed capture is
// close; closest: <capture_id>"); never a name of an artist or product.
struct FeatureResidual {
    std::string family;
    std::string value;
    double distance = 0.0;
    double tolerance = 1.0;
    Verdict verdict = Verdict::Green;
    std::string note;
};

struct ChainProposal {
    std::vector<ProposalStep> steps;
    std::vector<FeatureResidual> residuals;
};

// The cabinet step is AS Amp with its head off ("head_on" 0): AS Cab is no
// longer offered for insert.
inline bool cabinet_step(const ProposalStep& s) noexcept {
    if (s.plugin_id != "amp") return false;
    for (const auto& q : s.params)
        if (q.id == "head_on") return q.value < 0.5;
    return false;
}

// A cabinet step that plays its own response ("cab_box" 1), the one an IR
// is heard on.
inline bool takes_ir(const ProposalStep& s) noexcept {
    if (s.plugin_id == "cab") return true;  // the plug-in older sessions hold
    if (!cabinet_step(s)) return false;
    for (const auto& q : s.params)
        if (q.id == "cab_box") return q.value == 1.0;
    return false;
}

// Every step's plugin in `allowed`; a Bus step names its bus, others do not;
// a capture only on an amp with its head, an IR only where it is heard; finite numbers; residuals with
// a positive tolerance and the verdict their numbers give.
inline bool proposal_valid(const ChainProposal& p, const std::vector<std::string>& allowed, std::string& error) {
    for (const auto& s : p.steps) {
        bool ok = false;
        for (const auto& a : allowed) ok = ok || a == s.plugin_id;
        if (!ok) {
            error = "chain proposal: plugin '" + s.plugin_id + "' is not allowed here";
            return false;
        }
        if ((s.target == StepTarget::Bus && s.target_id.empty()) ||
            (s.target == StepTarget::Track && !s.target_id.empty())) {
            error = "chain proposal: a bus step names its bus; a track step names nothing";
            return false;
        }
        if ((!s.capture_id.empty() && (s.plugin_id != "amp" || cabinet_step(s))) || (!s.ir_id.empty() && !takes_ir(s))) {
            error = "chain proposal: capture only on amp, IR only on a cabinet step playing its own response";
            return false;
        }
        if (s.send_db && (s.target == StepTarget::Track || !std::isfinite(*s.send_db))) {
            error = "chain proposal: a send level only on an aux or bus step, finite";
            return false;
        }
        for (const auto& q : s.params)
            if (q.id.empty() || !std::isfinite(q.value)) {
                error = "chain proposal: '" + s.plugin_id + "' has an unnamed or non-finite parameter";
                return false;
            }
    }
    for (const auto& r : p.residuals)
        if (!std::isfinite(r.distance) || !(r.tolerance > 0.0) || verdict_for(r.distance, r.tolerance) != r.verdict) {
            error = "chain proposal: residual '" + r.family + "." + r.value + "' is inconsistent";
            return false;
        }
    return true;
}

// ---- JSON --------------------------------------------------------------

inline json::Value chain_proposal_json(const ChainProposal& p) {
    using json::Value;
    using tonematch_json::num;
    Value steps = Value::array();
    for (const auto& s : p.steps) {
        Value o = Value::object();
        o.set("target", Value::string(step_target_name(s.target)));
        if (!s.target_id.empty()) o.set("target_id", Value::string(s.target_id));
        o.set("plugin_id", Value::string(s.plugin_id));
        Value params = Value::array();
        for (const auto& q : s.params) {
            Value po = Value::object();
            po.set("id", Value::string(q.id));
            po.set("value", num(q.value));
            params.push(std::move(po));
        }
        o.set("params", std::move(params));
        if (!s.capture_id.empty()) o.set("capture_id", Value::string(s.capture_id));
        if (!s.ir_id.empty()) o.set("ir_id", Value::string(s.ir_id));
        if (s.send_db) o.set("send_db", num(*s.send_db));
        steps.push(std::move(o));
    }
    Value res = Value::array();
    for (const auto& r : p.residuals) {
        Value o = Value::object();
        o.set("family", Value::string(r.family));
        o.set("value", Value::string(r.value));
        o.set("distance", num(r.distance));
        o.set("tolerance", num(r.tolerance));
        o.set("verdict", Value::string(verdict_name(r.verdict)));
        o.set("note", Value::string(r.note));
        res.push(std::move(o));
    }
    Value root = Value::object();
    root.set("schema", Value::integer(kChainProposalSchema));
    root.set("steps", std::move(steps));
    root.set("residuals", std::move(res));
    return root;
}

namespace proposal_detail {

constexpr const char* kDoc = "chain proposal";

inline bool read_step(const json::Value& o, ProposalStep& s, std::string& error) {
    namespace tj = tonematch_json;
    std::string target;
    if (!tj::keys_ok(o, {"target", "target_id", "plugin_id", "params", "capture_id", "ir_id", "send_db"},
                     {"target", "plugin_id", "params"}, kDoc, error) ||
        !tj::read_string(o, "target", target, kDoc, error) || !tj::read_string(o, "plugin_id", s.plugin_id, kDoc, error))
        return false;
    if (!parse_step_target(target, s.target)) {
        error = "chain proposal: unknown target '" + target + "'";
        return false;
    }
    if ((o.find("target_id") && !tj::read_string(o, "target_id", s.target_id, kDoc, error)) ||
        (o.find("capture_id") && !tj::read_string(o, "capture_id", s.capture_id, kDoc, error)) ||
        (o.find("ir_id") && !tj::read_string(o, "ir_id", s.ir_id, kDoc, error)))
        return false;
    if (o.find("send_db")) {
        double d = 0.0;
        if (!tj::read_double(o, "send_db", d, kDoc, error)) return false;
        s.send_db = d;
    }
    const json::Value* params = o.find("params");
    if (!params->is_array()) {
        error = "chain proposal: 'params' is not an array";
        return false;
    }
    for (const auto& q : params->items()) {
        ProposalParam pp;
        if (!tj::keys_ok(q, {"id", "value"}, {"id", "value"}, kDoc, error) ||
            !tj::read_string(q, "id", pp.id, kDoc, error) || !tj::read_double(q, "value", pp.value, kDoc, error))
            return false;
        s.params.push_back(std::move(pp));
    }
    return true;
}

inline bool read_residual(const json::Value& o, FeatureResidual& r, std::string& error) {
    namespace tj = tonematch_json;
    std::string verdict;
    if (!tj::keys_ok(o, {"family", "value", "distance", "tolerance", "verdict", "note"},
                     {"family", "value", "distance", "tolerance", "verdict", "note"}, kDoc, error) ||
        !tj::read_string(o, "family", r.family, kDoc, error) || !tj::read_string(o, "value", r.value, kDoc, error) ||
        !tj::read_double(o, "distance", r.distance, kDoc, error) ||
        !tj::read_double(o, "tolerance", r.tolerance, kDoc, error) ||
        !tj::read_string(o, "verdict", verdict, kDoc, error) || !tj::read_string(o, "note", r.note, kDoc, error))
        return false;
    for (Verdict v : {Verdict::Green, Verdict::Amber, Verdict::Red})
        if (verdict == verdict_name(v)) {
            r.verdict = v;
            return true;
        }
    error = "chain proposal: unknown verdict '" + verdict + "'";
    return false;
}

}  // namespace proposal_detail

// Strict, and valid against `allowed` (see proposal_valid). Numbers went
// through a float, so a verdict is recomputed from the parsed figures; a
// producer writes figures whose float rounding keeps the verdict.
inline bool parse_chain_proposal(const json::Value& root, const std::vector<std::string>& allowed,
                                 ChainProposal& out, std::string& error) {
    namespace tj = tonematch_json;
    using namespace proposal_detail;
    std::int64_t schema = 0;
    if (!tj::keys_ok(root, {"schema", "steps", "residuals"}, {"schema", "steps", "residuals"}, kDoc, error) ||
        !tj::read_int(root, "schema", schema, kDoc, error))
        return false;
    if (schema != kChainProposalSchema) {
        error = "chain proposal: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    const json::Value* steps = root.find("steps");
    const json::Value* res = root.find("residuals");
    if (!steps->is_array() || !res->is_array()) {
        error = "chain proposal: 'steps' and 'residuals' must be arrays";
        return false;
    }
    ChainProposal p;
    for (const auto& s : steps->items()) {
        ProposalStep step;
        if (!read_step(s, step, error)) return false;
        p.steps.push_back(std::move(step));
    }
    for (const auto& r : res->items()) {
        FeatureResidual fr;
        if (!read_residual(r, fr, error)) return false;
        p.residuals.push_back(std::move(fr));
    }
    if (!proposal_valid(p, allowed, error)) return false;
    out = std::move(p);
    return true;
}

}  // namespace sonora::analyze

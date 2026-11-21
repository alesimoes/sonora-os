// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match progress line and report (tonematch_neural.h,
// ADR-0323 §5-§6). Offline only; never throws; every refusal is listed.
#include "sonora/analyze/tonematch_neural.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "sonora/json/json.h"

namespace sonora::analyze {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;
namespace tm = sonora::tonematch;

const Value* field(const Value& o, const char* key, Refusals& r, const char* where) {
    const Value* v = o.find(key);
    if (v == nullptr) r.push_back(std::string(where) + ": missing " + key);
    return v;
}

bool get_float(const Value& o, const char* key, float& out, Refusals& r, const char* where) {
    const Value* v = field(o, key, r, where);
    if (v == nullptr) return false;
    if (!v->is_number() || !v->to_float(out) || !std::isfinite(out)) {
        r.push_back(std::string(where) + ": " + key + " is not a finite number");
        return false;
    }
    return true;
}

bool get_int(const Value& o, const char* key, long& out, Refusals& r, const char* where) {
    const Value* v = field(o, key, r, where);
    std::int64_t n = 0;
    if (v == nullptr) return false;
    if (!v->is_number() || !v->to_int64(n)) {
        r.push_back(std::string(where) + ": " + key + " is not an integer");
        return false;
    }
    out = static_cast<long>(n);
    return true;
}

const std::string* get_string(const Value& o, const char* key, Refusals& r, const char* where) {
    const Value* v = field(o, key, r, where);
    if (v == nullptr) return nullptr;
    if (!v->is_string()) {
        r.push_back(std::string(where) + ": " + key + " is not a string");
        return nullptr;
    }
    return &v->text();
}

bool get_bool(const Value& o, const char* key, bool& out, Refusals& r, const char* where) {
    const Value* v = field(o, key, r, where);
    if (v == nullptr) return false;
    if (!v->is_bool()) {
        r.push_back(std::string(where) + ": " + key + " is not a boolean");
        return false;
    }
    out = v->as_bool();
    return true;
}

template <class E>
void get_enum(const Value& o, const char* key, E& out, bool (*parse)(std::string_view, E&) noexcept, Refusals& r,
              const char* where) {
    if (const std::string* s = get_string(o, key, r, where))
        if (!parse(*s, out)) r.push_back(std::string(where) + ": unknown " + key + " " + *s);
}

Value scores_value(const std::vector<std::pair<std::string, float>>& scores) {
    Value o = Value::object();
    for (const auto& s : scores) o.set(s.first, Value::number_float(s.second));
    return o;
}

void read_scores(const Value& o, std::vector<std::pair<std::string, float>>& out, Refusals& r, const char* where) {
    const Value* v = field(o, "scores", r, where);
    if (v == nullptr) return;
    if (!v->is_object()) {
        r.push_back(std::string(where) + ": scores is not an object");
        return;
    }
    for (const auto& kv : v->members()) {
        float f = 0.0f;
        if (!kv.second.is_number() || !kv.second.to_float(f) || !std::isfinite(f))
            r.push_back(std::string(where) + ": scores: " + kv.first + " is not a finite number");
        else
            out.emplace_back(kv.first, f);
    }
}

// The canonical writer indents; a progress line must be one line. Real
// newlines only ever follow structure (string content is escaped), so
// dropping each newline and its indent leaves valid, equal JSON.
std::string one_line(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\n') {
            out += text[i];
            continue;
        }
        while (i + 1 < text.size() && text[i + 1] == ' ') ++i;
    }
    return out;
}

bool parse_root(std::string_view text, Value& root, Refusals& r, const char* where) {
    json::Error err;
    if (!json::parse(text, root, err)) {
        r.push_back(std::string(where) + ": not valid JSON: " + err.message);
        return false;
    }
    if (!root.is_object()) {
        r.push_back(std::string(where) + ": not an object");
        return false;
    }
    return true;
}

Value asset_value(const tm::ToneModelAsset& a) {
    Value m = Value::object();
    m.set("sha256", Value::string(a.sha256));
    m.set("path", Value::string(a.relative_path));
    m.set("architecture", Value::string(tm::architecture_name(a.architecture)));
    if (!a.eco_sha256.empty()) {
        m.set("eco_sha256", Value::string(a.eco_sha256));
        m.set("eco_path", Value::string(a.eco_relative_path));
    }
    return m;
}

void read_asset(const Value& m, tm::ToneModelAsset& a, Refusals& r) {
    constexpr const char* w = "report: model";
    if (!m.is_object()) {
        r.push_back("report: model is not an object");
        return;
    }
    if (const std::string* s = get_string(m, "sha256", r, w)) a.sha256 = *s;
    if (const std::string* s = get_string(m, "path", r, w)) a.relative_path = *s;
    get_enum(m, "architecture", a.architecture, &tm::parse_architecture, r, w);
    if (m.find("eco_sha256") != nullptr || m.find("eco_path") != nullptr) {
        if (const std::string* s = get_string(m, "eco_sha256", r, w)) a.eco_sha256 = *s;
        if (const std::string* s = get_string(m, "eco_path", r, w)) a.eco_relative_path = *s;
    }
    for (std::string& e : tm::validate_asset(a)) r.push_back("report: model: " + e);
}

Value feature_value(const FeatureRow& f) {
    Value o = Value::object();
    o.set("name", Value::string(f.name));
    o.set("unit", Value::string(f.unit));
    o.set("residual", Value::number_float(f.residual));
    o.set("gate", Value::number_float(f.gate));
    o.set("passed", Value::boolean(f.passed));
    o.set("reason", Value::string(f.reason));
    return o;
}

void read_feature(const Value& v, FeatureRow& f, Refusals& r) {
    constexpr const char* w = "report: feature";
    if (!v.is_object()) {
        r.push_back("report: a feature is not an object");
        return;
    }
    if (const std::string* s = get_string(v, "name", r, w)) f.name = *s;
    if (const std::string* s = get_string(v, "unit", r, w)) f.unit = *s;
    get_float(v, "residual", f.residual, r, w);
    get_float(v, "gate", f.gate, r, w);
    get_bool(v, "passed", f.passed, r, w);
    if (const std::string* s = get_string(v, "reason", r, w)) f.reason = *s;
    if (!f.passed && f.reason.empty()) r.push_back("report: feature " + f.name + " missed without a reason");
}

}  // namespace

const char* fit_phase_name(FitPhase p) noexcept {
    switch (p) {
    case FitPhase::Baseline: return "baseline";
    case FitPhase::WarmStart: return "warm_start";
    case FitPhase::Fitting: return "fitting";
    case FitPhase::Verifying: return "verifying";
    case FitPhase::Shape: return "shape";
    case FitPhase::Timbre: return "timbre";
    case FitPhase::Voice: return "voice";
    }
    return "baseline";
}

bool parse_fit_phase(std::string_view s, FitPhase& out) noexcept {
    for (FitPhase p : {FitPhase::Baseline, FitPhase::WarmStart, FitPhase::Fitting, FitPhase::Verifying,
                       FitPhase::Shape, FitPhase::Timbre, FitPhase::Voice})
        if (s == fit_phase_name(p)) {
            out = p;
            return true;
        }
    return false;
}

const char* fit_stop_name(FitStop s) noexcept {
    switch (s) {
    case FitStop::Done: return "done";
    case FitStop::GoodEnough: return "good_enough";
    case FitStop::Cancelled: return "cancelled";
    case FitStop::Budget: return "budget";
    }
    return "done";
}

bool parse_fit_stop(std::string_view s, FitStop& out) noexcept {
    for (FitStop f : {FitStop::Done, FitStop::GoodEnough, FitStop::Cancelled, FitStop::Budget})
        if (s == fit_stop_name(f)) {
            out = f;
            return true;
        }
    return false;
}

std::string format_progress_line(const TrainerProgress& p) {
    Value o = Value::object();
    o.set("schema", Value::string(kTonematchProgressSchema));
    o.set("phase", Value::string(fit_phase_name(p.phase)));
    o.set("step", Value::integer(p.step));
    o.set("total_steps", Value::integer(p.total_steps));
    if (p.has_loss) o.set("loss", Value::number_float(p.loss));
    o.set("eta_s", Value::number_float(p.eta_s));
    o.set("scores", scores_value(p.scores));
    o.set("beats_baseline", Value::boolean(p.beats_baseline));
    std::string text, error;
    if (!json::write(o, text, error)) return {};
    while (!text.empty() && text.back() == '\n') text.pop_back();
    return one_line(text);
}

std::vector<std::string> parse_progress_line(std::string_view line, TrainerProgress& out) {
    constexpr const char* w = "progress";
    Refusals r;
    out = TrainerProgress{};
    Value root;
    if (!parse_root(line, root, r, w)) return r;
    const std::string* schema = get_string(root, "schema", r, w);
    if (schema != nullptr && *schema != kTonematchProgressSchema) r.push_back("progress: unknown schema " + *schema);
    get_enum(root, "phase", out.phase, &parse_fit_phase, r, w);
    get_int(root, "step", out.step, r, w);
    get_int(root, "total_steps", out.total_steps, r, w);
    if (root.find("loss") != nullptr) out.has_loss = get_float(root, "loss", out.loss, r, w);
    get_float(root, "eta_s", out.eta_s, r, w);
    read_scores(root, out.scores, r, w);
    get_bool(root, "beats_baseline", out.beats_baseline, r, w);
    if (out.step < 0 || out.total_steps < 0 || out.step > out.total_steps)
        r.push_back("progress: step outside 0..total_steps");
    if (out.eta_s < 0.0f) r.push_back("progress: negative eta_s");
    return r;
}

std::string format_neural_report(const TonematchNeuralReport& rep) {
    Value o = Value::object();
    o.set("schema", Value::integer(kTonematchNeuralReportSchema));
    o.set("mode", Value::string(tm::mode_name(rep.mode)));
    o.set("tier", Value::string(tm::tier_name(rep.tier)));
    o.set("kept", Value::string(rep.kept == Kept::Neural ? "neural" : "chain"));
    o.set("stop", Value::string(fit_stop_name(rep.stop)));
    o.set("baseline_score", Value::number_float(rep.baseline_score));
    if (rep.has_model) {
        o.set("neural_score", Value::number_float(rep.neural_score));
        o.set("model", asset_value(rep.model));
    }
    Value features = Value::array();
    for (const FeatureRow& f : rep.features) features.push(feature_value(f));
    o.set("features", std::move(features));
    std::string text, error;
    if (!json::write(o, text, error)) return {};
    return text;
}

std::vector<std::string> parse_neural_report(std::string_view text, TonematchNeuralReport& out) {
    constexpr const char* w = "report";
    Refusals r;
    out = TonematchNeuralReport{};
    Value root;
    if (!parse_root(text, root, r, w)) return r;
    long schema = 0;
    if (get_int(root, "schema", schema, r, w) && schema != kTonematchNeuralReportSchema)
        r.push_back("report: unsupported schema " + std::to_string(schema));
    get_enum(root, "mode", out.mode, &tm::parse_mode, r, w);
    get_enum(root, "tier", out.tier, &tm::parse_tier, r, w);
    if (const std::string* k = get_string(root, "kept", r, w)) {
        if (*k == "neural") out.kept = Kept::Neural;
        else if (*k != "chain") r.push_back("report: unknown kept " + *k);
    }
    get_enum(root, "stop", out.stop, &parse_fit_stop, r, w);
    get_float(root, "baseline_score", out.baseline_score, r, w);
    if (const Value* m = root.find("model")) {
        out.has_model = true;
        read_asset(*m, out.model, r);
        get_float(root, "neural_score", out.neural_score, r, w);
    }
    if (const Value* f = field(root, "features", r, w)) {
        if (!f->is_array()) r.push_back("report: features is not an array");
        else
            for (const Value& v : f->items()) {
                out.features.emplace_back();
                read_feature(v, out.features.back(), r);
            }
    }
    if (!tm::tier_within(out.tier, tm::ceiling(out.mode)))
        r.push_back(std::string("report: tier ") + tm::tier_name(out.tier) + " is beyond mode " +
                    tm::mode_name(out.mode));
    // Never worse than the chain (ADR-0324 §3): keeping the network needs one
    // that scored at least as well as the baseline.
    if (out.kept == Kept::Neural && (!out.has_model || out.neural_score > out.baseline_score))
        r.push_back("report: kept neural without a model that beats the baseline");
    return r;
}

}  // namespace sonora::analyze

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The report of a Master run, schema 1: what the interface applies and shows,
// and what is written beside the bounce for a person to read.
#include <cmath>

#include "sonora/analyze/master2.h"
#include "sonora/json/json.h"

namespace sonora::analyze::master2 {

namespace {

using json::Value;

constexpr std::size_t kMaxList = 256;  // a hostile file does not grow without bound

Value num(double v) { return Value::number_float(std::isfinite(v) ? static_cast<float>(v) : 0.0f); }

Value settings(const std::vector<Setting>& list) {
    Value o = Value::object();
    for (const Setting& s : list) o.set(s.id, num(s.value));
    return o;
}

Value reason(const m2::Reason& r) {
    Value o = Value::object();
    o.set("code", Value::string(r.code));
    Value f = Value::array();
    for (const double d : r.figures) f.push(num(d));
    o.set("figures", std::move(f));
    o.set("text", Value::string(reason_text(r)));
    return o;
}

Value before_json(const Figures& f) {
    Value o = Value::object();
    o.set("seconds", num(f.seconds));
    o.set("integrated_lufs", num(f.integrated_lufs));
    o.set("true_peak_dbtp", num(f.true_peak_dbtp));
    o.set("loudness_range_lu", num(f.loudness_range_lu));
    o.set("peak_to_loudness_db", num(f.peak_to_loudness));
    o.set("correlation", num(f.correlation));
    o.set("low_end_spread_db", num(f.low_spread_db));
    o.set("hits_over_low_end_db", num(f.hit_db));
    o.set("kick_hz", num(f.kick_hz));
    o.set("tom_hz", num(f.tom_hz));
    return o;
}

Value after_json(const Outcome& a) {
    Value o = Value::object();
    o.set("integrated_lufs", num(a.integrated_lufs));
    o.set("true_peak_dbtp", num(a.true_peak_dbtp));
    o.set("loudness_range_lu", num(a.loudness_range_lu));
    o.set("peak_to_loudness_db", num(a.peak_to_loudness));
    o.set("correlation", num(a.correlation));
    if (a.mp3_true_peak_dbtp > -200.0) o.set("mp3_true_peak_dbtp", num(a.mp3_true_peak_dbtp));
    return o;
}

bool number(const Value& o, const char* key, double& out, std::string& error) {
    const Value* v = o.find(key);
    double d = 0.0;
    if (v == nullptr || !v->is_number() || !v->to_double(d) || !std::isfinite(d)) {
        error = std::string("mastering report: '") + key + "' is missing or not a number";
        return false;
    }
    out = d;
    return true;
}

bool flag(const Value& o, const char* key, bool& out, std::string& error) {
    const Value* v = o.find(key);
    if (v == nullptr || !v->is_bool()) {
        error = std::string("mastering report: '") + key + "' is missing or not true or false";
        return false;
    }
    out = v->as_bool();
    return true;
}

bool known_setting(const std::string& id, double value) {
    const native::Descriptor& d = native::mastering2_descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        // The slack is the report's float rounding.
        if (id == d.params[i].id) return value >= d.params[i].min - 1e-3 && value <= d.params[i].max + 1e-3;
    return false;
}

bool read_settings(const Value& o, const char* key, std::vector<Setting>& out, std::string& error) {
    const Value* v = o.find(key);
    if (v == nullptr || !v->is_object() || v->members().size() > kMaxList) {
        error = std::string("mastering report: '") + key + "' is missing or too long";
        return false;
    }
    for (const auto& [id, value] : v->members()) {
        double d = 0.0;
        if (!value.is_number() || !value.to_double(d) || !known_setting(id, d)) {
            error = "mastering report: '" + id + "' is not a setting of this console";
            return false;
        }
        out.push_back({id, d});
    }
    return true;
}

bool read_texts(const Value& o, const char* key, std::vector<std::string>& out, std::string& error) {
    const Value* v = o.find(key);
    if (v == nullptr || !v->is_array() || v->items().size() > kMaxList) {
        error = std::string("mastering report: '") + key + "' is missing or too long";
        return false;
    }
    for (const Value& item : v->items()) {
        const Value* text = item.is_object() ? item.find("text") : nullptr;
        if (text == nullptr || !text->is_string()) {
            error = "mastering report: a reason has no text";
            return false;
        }
        out.push_back(text->text());
    }
    return true;
}

bool read_stages(const Value& root, ReportView& out, std::string& error) {
    const Value* list = root.find("stages");
    if (list == nullptr || !list->is_array() || list->items().size() != m2::kStages) {
        error = "mastering report: it does not have fourteen stages";
        return false;
    }
    for (std::uint32_t s = 0; s < m2::kStages; ++s) {
        const Value& o = list->items()[s];
        ReportStage& stage = out.stage[s];
        if (!o.is_object() || !flag(o, "on", stage.on, error) || !flag(o, "manual", stage.manual, error) ||
            !read_settings(o, "set", stage.set, error) || !read_texts(o, "reasons", stage.reasons, error)) {
            if (error.empty()) error = "mastering report: a stage is not an object";
            return false;
        }
    }
    return true;
}

}  // namespace

std::string write_report(const Report& r, std::string& error) {
    Value root = Value::object();
    root.set("schema", Value::integer(kReportSchema));
    Value target = Value::object();
    target.set("integrated_lufs", num(r.request.target_lufs));
    target.set("ceiling_dbtp", num(r.request.ceiling_dbtp));
    root.set("target", std::move(target));
    root.set("before", before_json(r.before));
    root.set("after", after_json(r.after));
    Value stages = Value::array();
    for (std::uint32_t s = 0; s < m2::kStages; ++s) {
        const StagePlan& stage = r.plan.stage[s];
        Value o = Value::object();
        o.set("stage", Value::integer(s + 1));  // as the operator counts them
        o.set("on", Value::boolean(stage.on));
        o.set("manual", Value::boolean(stage.manual));
        o.set("set", settings(stage.set));
        Value reasons = Value::array();
        for (const m2::Reason& w : stage.reasons) reasons.push(reason(w));
        o.set("reasons", std::move(reasons));
        stages.push(std::move(o));
    }
    root.set("stages", std::move(stages));
    root.set("console", settings(r.plan.console));
    Value fixes = Value::array();
    for (const m2::Reason& w : r.plan.fix_in_mix) fixes.push(reason(w));
    root.set("fix_in_mix", std::move(fixes));
    Value profile;
    json::Error parse_error;
    if (!json::parse(m2::write_profile(r.plan.profile), profile, parse_error)) {
        error = "the mastering profile cannot be written: " + parse_error.message;
        return {};
    }
    root.set("profile", std::move(profile));
    std::string text;
    if (!json::write(root, text, error)) return {};
    return text;
}

bool read_report(const std::string& text, ReportView& out, std::string& error) {
    error.clear();
    Value root;
    json::Error parse_error;
    if (!json::parse(text, root, parse_error) || !root.is_object()) {
        error = "the mastering report is not valid JSON: " + parse_error.message;
        return false;
    }
    std::int64_t schema = 0;
    const Value* v = root.find("schema");
    if (v == nullptr || !v->is_number() || !v->to_int64(schema) || schema != kReportSchema) {
        error = "the mastering report is of a schema this version does not know";
        return false;
    }
    const Value *target = root.find("target"), *before = root.find("before"), *after = root.find("after");
    const Value* profile = root.find("profile");
    if (target == nullptr || !target->is_object() || before == nullptr || !before->is_object() || after == nullptr ||
        !after->is_object() || profile == nullptr || !profile->is_object()) {
        error = "the mastering report has no target, figures or profile";
        return false;
    }
    ReportView r;
    if (!number(*target, "integrated_lufs", r.target_lufs, error) ||
        !number(*target, "ceiling_dbtp", r.ceiling_dbtp, error) ||
        !number(*before, "integrated_lufs", r.before_lufs, error) ||
        !number(*before, "true_peak_dbtp", r.before_peak_dbtp, error) ||
        !number(*after, "integrated_lufs", r.after_lufs, error) ||
        !number(*after, "true_peak_dbtp", r.after_peak_dbtp, error) || !read_stages(root, r, error) ||
        (after->find("mp3_true_peak_dbtp") != nullptr &&
         !number(*after, "mp3_true_peak_dbtp", r.mp3_peak_dbtp, error)) ||
        !read_settings(root, "console", r.console, error) || !read_texts(root, "fix_in_mix", r.fix_in_mix, error))
        return false;
    m2::Profile checked;
    if (!json::write(*profile, r.profile, error) || !m2::read_profile(r.profile, checked, error)) return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze::master2

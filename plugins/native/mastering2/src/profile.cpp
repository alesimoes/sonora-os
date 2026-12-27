// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/mastering2/profile.h"

#include <cmath>
#include <utility>

#include "sonora/json/json.h"
#include "sonora/native/mastering2.h"

namespace sonora::native::mastering2 {

namespace {

using json::Value;

// A hostile state must not make the loader allocate without bound.
constexpr std::size_t kMaxItems = 256;

Value number(double v) { return Value::number_float(std::isfinite(v) ? static_cast<float>(v) : 0.0f); }

bool get(const Value& o, const char* key, double lo, double hi, double& out, std::string& error) {
    const Value* v = o.find(key);
    double d = 0.0;
    if (v == nullptr || !v->is_number() || !v->to_double(d) || !(d >= lo) || !(d <= hi)) {
        error = std::string("profile '") + key + "' is missing or out of range";
        return false;
    }
    out = d;
    return true;
}

// Null when absent; an error when present and not a short array.
bool list(const Value& root, const char* key, const Value*& out, std::string& error) {
    out = root.find(key);
    if (out != nullptr && (!out->is_array() || out->items().size() > kMaxItems)) {
        error = std::string("profile '") + key + "' is not a short list";
        return false;
    }
    return true;
}

bool read_corridor(const Value& root, Profile& p, std::string& error) {
    const Value* a = nullptr;
    if (!list(root, "low_corridor_db", a, error)) return false;
    if (a == nullptr) return true;
    if (a->items().size() != kCorridorBands) {
        error = "profile 'low_corridor_db' does not have one value per band";
        return false;
    }
    for (std::uint32_t i = 0; i < kCorridorBands; ++i) {
        double d = 0.0;
        if (!a->items()[i].is_number() || !a->items()[i].to_double(d) || !(std::fabs(d) <= 60.0)) {
            error = "profile 'low_corridor_db' holds a value that is not a level";
            return false;
        }
        p.corridor_db[i] = d;
    }
    p.has_corridor = true;
    return true;
}

bool read_resonances(const Value& root, Profile& p, std::string& error) {
    const Value* a = nullptr;
    if (!list(root, "resonances", a, error)) return false;
    if (a == nullptr) return true;
    for (const Value& v : a->items()) {
        Resonance r;
        if (!v.is_object() || !get(v, "hz", 1.0, 96000.0, r.hz, error) ||
            !get(v, "excess_db", -60.0, 60.0, r.excess_db, error)) {
            if (error.empty()) error = "a profile resonance is not an object";
            return false;
        }
        p.resonances.push_back(r);
    }
    return true;
}

bool read_reasons(const Value& root, Profile& p, std::string& error) {
    const Value* a = nullptr;
    if (!list(root, "reasons", a, error)) return false;
    if (a == nullptr) return true;
    for (const Value& v : a->items()) {
        const Value* code = v.is_object() ? v.find("code") : nullptr;
        double stage = 0.0;
        if (code == nullptr || !code->is_string() || code->text().empty()) {
            error = "a profile reason has no code";
            return false;
        }
        if (!get(v, "stage", 1.0, kStages, stage, error)) return false;
        Reason r;
        r.stage = static_cast<std::uint32_t>(std::lround(stage)) - 1;
        r.code = code->text();
        const Value* f = nullptr;
        if (!list(v, "figures", f, error)) return false;
        if (f != nullptr) {
            for (const Value& x : f->items()) {
                double d = 0.0;
                if (!x.is_number() || !x.to_double(d)) {
                    error = "a profile reason's figure is not a number";
                    return false;
                }
                r.figures.push_back(d);
            }
        }
        p.reasons.push_back(std::move(r));
    }
    return true;
}

}  // namespace

std::string write_profile(const Profile& p) {
    if (!p.measured) return {};
    Value root = Value::object();
    root.set("schema", Value::integer(kProfileSchema));
    root.set("integrated_lufs", number(p.integrated_lufs));
    root.set("true_peak_dbtp", number(p.true_peak_dbtp));
    if (p.has_corridor) {
        Value a = Value::array();
        for (const double d : p.corridor_db) a.push(number(d));
        root.set("low_corridor_db", std::move(a));
    }
    root.set("kick_hz", number(p.kick_hz));
    root.set("tom_hz", number(p.tom_hz));
    Value res = Value::array();
    for (const Resonance& r : p.resonances) {
        Value o = Value::object();
        o.set("hz", number(r.hz));
        o.set("excess_db", number(r.excess_db));
        res.push(std::move(o));
    }
    root.set("resonances", std::move(res));
    Value reasons = Value::array();
    for (const Reason& r : p.reasons) {
        Value o = Value::object();
        o.set("stage", Value::integer(static_cast<std::int64_t>(r.stage) + 1));  // as the operator counts them
        o.set("code", Value::string(r.code));
        Value f = Value::array();
        for (const double d : r.figures) f.push(number(d));
        o.set("figures", std::move(f));
        reasons.push(std::move(o));
    }
    root.set("reasons", std::move(reasons));
    std::string text, error;
    if (!json::write(root, text, error)) return {};
    return text;
}

bool read_profile(const std::string& text, Profile& out, std::string& error) {
    if (text.empty()) {
        out = Profile{};
        return true;
    }
    Value root;
    json::Error parse_error;
    if (!json::parse(text, root, parse_error) || !root.is_object()) {
        error = "the mastering profile is not valid JSON: " + parse_error.message;
        return false;
    }
    std::int64_t schema = 0;
    const Value* s = root.find("schema");
    if (s == nullptr || !s->is_number() || !s->to_int64(schema) || schema != kProfileSchema) {
        error = "the mastering profile is of a schema this version does not know";
        return false;
    }
    Profile p;
    p.measured = true;
    error.clear();
    if (!get(root, "integrated_lufs", -200.0, 20.0, p.integrated_lufs, error) ||
        !get(root, "true_peak_dbtp", -200.0, 40.0, p.true_peak_dbtp, error) ||
        !get(root, "kick_hz", 0.0, 500.0, p.kick_hz, error) || !get(root, "tom_hz", 0.0, 500.0, p.tom_hz, error) ||
        !read_corridor(root, p, error) || !read_resonances(root, p, error) || !read_reasons(root, p, error)) {
        return false;
    }
    out = std::move(p);
    return true;
}

}  // namespace sonora::native::mastering2

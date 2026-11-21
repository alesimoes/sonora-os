// SPDX-License-Identifier: GPL-3.0-or-later
//
// Canonical writer (ADR-0330 §2). Key order here IS the format's key order;
// changing it changes every content hash, so it is a format version bump.
#include <algorithm>
#include <cmath>

#include "sonora/json/json.h"
#include "sonora/presets/preset_codec.h"
#include "sonora/sha256.h"

namespace sonora::presets {
namespace {

using json::Value;

// Records the first non-finite number by field; json::write would refuse it
// too, but without the field's name.
struct Builder {
    Errors& errors;

    Value num(float f, const std::string& field) {
        if (!std::isfinite(f)) errors.push_back({field, "not a finite number"});
        return Value::number_float(std::isfinite(f) ? f : 0.0f);
    }
    void opt(Value& obj, const char* key, const std::optional<float>& v,
             const std::string& field) {
        if (v) obj.set(key, num(*v, field + "." + key));
    }
};

Value style_value(const Style& s, Builder& b) {
    Value o = Value::object();
    std::vector<std::string> tags = s.tags;
    std::sort(tags.begin(), tags.end());
    Value t = Value::array();
    for (const auto& tag : tags) t.push(Value::string(tag));
    o.set("tags", std::move(t));
    b.opt(o, "tilt_db_oct", s.tilt_db_oct, "style");
    b.opt(o, "low_db", s.low_db, "style");
    b.opt(o, "mid_db", s.mid_db, "style");
    b.opt(o, "high_db", s.high_db, "style");
    b.opt(o, "crest_db", s.crest_db, "style");
    b.opt(o, "lufs", s.lufs, "style");
    if (s.gain_class) o.set("gain_class", Value::string(to_string(*s.gain_class)));
    return o;
}

Value chain_value(const std::vector<ChainSlot>& chain, Builder& b) {
    std::vector<const ChainSlot*> sorted;
    for (const auto& c : chain) sorted.push_back(&c);
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const ChainSlot* x, const ChainSlot* y) { return x->slot < y->slot; });
    Value a = Value::array();
    for (const ChainSlot* c : sorted) {
        const std::string field = "chain[" + std::to_string(c->slot) + "]";
        Value o = Value::object();
        o.set("plugin_id", Value::string(c->plugin_id));
        o.set("slot", Value::integer(c->slot));
        Value params = Value::object();
        for (const auto& kv : c->params)  // std::map: sorted by id
            params.set(kv.first, b.num(kv.second, field + ".params." + kv.first));
        o.set("params", std::move(params));
        a.push(std::move(o));
    }
    return a;
}

Value targets_value(const Targets& t, Builder& b) {
    Value o = Value::object();
    Value curve = Value::array();
    for (std::size_t i = 0; i < t.curve.size(); ++i) {
        const std::string f = "targets.curve[" + std::to_string(i) + "]";
        Value pt = Value::array();
        pt.push(b.num(t.curve[i].hz, f));
        pt.push(b.num(t.curve[i].db, f));
        curve.push(std::move(pt));
    }
    o.set("curve", std::move(curve));
    o.set("curve_tolerance_db", b.num(t.curve_tolerance_db, "targets.curve_tolerance_db"));
    Value metrics = Value::object();
    for (const auto& kv : t.metrics) {
        const std::string f = "targets.metrics." + kv.first;
        Value m = Value::object();
        m.set("value", b.num(kv.second.value, f + ".value"));
        m.set("tolerance", b.num(kv.second.tolerance, f + ".tolerance"));
        metrics.set(kv.first, std::move(m));
    }
    o.set("metrics", std::move(metrics));
    return o;
}

Value provenance_value(const Provenance& p) {
    Value g = Value::object();
    g.set("tool", Value::string(p.generator.tool));
    g.set("version", Value::string(p.generator.version));
    g.set("seed", Value::integer(p.generator.seed));
    g.set("recipe", Value::string(p.generator.recipe));
    Value o = Value::object();
    o.set("source", Value::string(to_string(p.source)));
    o.set("created", Value::string(p.created));
    o.set("generator", std::move(g));
    return o;
}

Value licence_value(const Licence& l) {
    Value o = Value::object();
    o.set("spdx", Value::string(l.spdx));
    o.set("attribution", Value::string(l.attribution));
    o.set("non_commercial", Value::boolean(l.non_commercial));
    return o;
}

// The document, with `hash` as its second member when non-empty.
Value document(const Preset& p, const std::string& hash, Builder& b) {
    Value o = Value::object();
    o.set("format", Value::string(kFormat));
    if (!hash.empty()) o.set("sha256", Value::string(hash));
    o.set("family", Value::string(to_string(p.family)));
    o.set("name", Value::string(p.name));
    o.set("notes", Value::string(p.notes));
    o.set("style", style_value(p.style, b));
    o.set("chain", chain_value(p.chain, b));
    if (p.neural) {
        Value n = Value::object();
        n.set("sha256", Value::string(p.neural->sha256));
        n.set("role", Value::string(to_string(p.neural->role)));
        if (p.neural->eco_sha256) n.set("eco_sha256", Value::string(*p.neural->eco_sha256));
        o.set("neural", std::move(n));
    }
    o.set("targets", targets_value(p.targets, b));
    o.set("provenance", provenance_value(p.provenance));
    o.set("licence", licence_value(p.licence));
    return o;
}

bool write_value(const Value& v, std::string& out, Errors& errors) {
    std::string err;
    if (json::write(v, out, err)) return true;
    errors.push_back({"", err});
    return false;
}

}  // namespace

std::string describe(const Errors& errors) {
    std::string s;
    for (const auto& e : errors) {
        if (!s.empty()) s += "; ";
        s += e.field.empty() ? e.reason : e.field + ": " + e.reason;
    }
    return s;
}

std::string content_sha256(const Preset& p) {
    Errors errors;
    Builder b{errors};
    const Value doc = document(p, "", b);
    std::string bytes;
    if (!errors.empty() || !write_value(doc, bytes, errors)) return {};
    return sha256_hex(bytes);
}

bool write_preset(const Preset& p, std::string& out, Errors& errors) {
    const std::size_t before = errors.size();
    Builder b{errors};
    document(p, "", b);  // surfaces non-finite fields by name
    if (errors.size() != before) return false;
    const std::string hash = content_sha256(p);
    if (hash.empty()) {
        errors.push_back({"", "could not hash the document"});
        return false;
    }
    out.clear();
    return write_value(document(p, hash, b), out, errors);
}

}  // namespace sonora::presets

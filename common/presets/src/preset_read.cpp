// SPDX-License-Identifier: GPL-3.0-or-later
//
// Strict reader (ADR-0330 §2): every structural refusal is collected, and
// `out` is assigned only when there were none, so a caller can never hold a
// half-read preset.
#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "sonora/json/json.h"
#include "sonora/presets/preset_codec.h"

namespace sonora::presets {
namespace {

using json::Value;

class Reader {
public:
    explicit Reader(Errors& errors) : errors_(errors) {}

    void fail(const std::string& field, const std::string& reason) {
        errors_.push_back({field, reason});
    }

    // Refuses keys outside `allowed` and reports each missing `required`.
    bool object(const Value* v, const std::string& field,
                std::initializer_list<const char*> required,
                std::initializer_list<const char*> optional = {}) {
        if (!v || !v->is_object()) {
            fail(field, v ? "not an object" : "missing");
            return false;
        }
        for (const auto& m : v->members()) {
            const auto known = [&](std::initializer_list<const char*> l) {
                return std::any_of(l.begin(), l.end(),
                                   [&](const char* k) { return m.first == k; });
            };
            if (!known(required) && !known(optional))
                fail(join(field, m.first), "unknown key");
        }
        for (const char* k : required)
            if (!v->find(k)) fail(join(field, k), "missing");
        return true;
    }

    void str(const Value& o, const char* key, const std::string& field, std::string& out) {
        const Value* v = o.find(key);
        if (!v) return;  // reported by object()
        if (!v->is_string()) return fail(join(field, key), "not a string");
        out = v->text();
    }

    bool num(const Value* v, const std::string& field, float& out) {
        if (!v || !v->is_number()) {
            fail(field, v ? "not a number" : "missing");
            return false;
        }
        if (!v->to_float(out) || !std::isfinite(out)) {
            fail(field, "number out of range");
            return false;
        }
        return true;
    }

    void opt_num(const Value& o, const char* key, const std::string& field,
                 std::optional<float>& out) {
        const Value* v = o.find(key);
        if (!v) return;
        float f = 0.0f;
        if (num(v, join(field, key), f)) out = f;
    }

    bool integer(const Value* v, const std::string& field, std::int64_t& out) {
        if (!v || !v->is_number() || !v->to_int64(out)) {
            fail(field, v ? "not an integer" : "missing");
            return false;
        }
        return true;
    }

    static std::string join(const std::string& a, const std::string& b) {
        return a.empty() ? b : a + "." + b;
    }

private:
    Errors& errors_;
};

void read_style(Reader& r, const Value* v, Style& s) {
    if (!r.object(v, "style", {"tags"},
                  {"tilt_db_oct", "low_db", "mid_db", "high_db", "crest_db", "lufs",
                   "gain_class"}))
        return;
    if (const Value* tags = v->find("tags")) {
        if (!tags->is_array()) {
            r.fail("style.tags", "not an array");
        } else {
            for (const auto& t : tags->items()) {
                if (!t.is_string()) r.fail("style.tags", "not a string");
                else s.tags.push_back(t.text());
            }
        }
    }
    r.opt_num(*v, "tilt_db_oct", "style", s.tilt_db_oct);
    r.opt_num(*v, "low_db", "style", s.low_db);
    r.opt_num(*v, "mid_db", "style", s.mid_db);
    r.opt_num(*v, "high_db", "style", s.high_db);
    r.opt_num(*v, "crest_db", "style", s.crest_db);
    r.opt_num(*v, "lufs", "style", s.lufs);
    if (const Value* g = v->find("gain_class")) {
        GainClass gc;
        if (!g->is_string() || !gain_class_from(g->text(), gc))
            r.fail("style.gain_class", "unknown gain class");
        else
            s.gain_class = gc;
    }
}

void read_chain(Reader& r, const Value* v, std::vector<ChainSlot>& chain) {
    if (!v || !v->is_array()) return r.fail("chain", v ? "not an array" : "missing");
    for (std::size_t i = 0; i < v->items().size(); ++i) {
        const Value& e = v->items()[i];
        const std::string f = "chain[" + std::to_string(i) + "]";
        if (!r.object(&e, f, {"plugin_id", "slot", "params"})) continue;
        ChainSlot c;
        r.str(e, "plugin_id", f, c.plugin_id);
        std::int64_t slot = 0;
        if (e.find("slot") && r.integer(e.find("slot"), f + ".slot", slot)) {
            if (slot < 0 || slot >= 1000) r.fail(f + ".slot", "out of range");
            else c.slot = static_cast<int>(slot);
        }
        const Value* params = e.find("params");
        if (params && !params->is_object()) r.fail(f + ".params", "not an object");
        if (params && params->is_object()) {
            for (const auto& m : params->members()) {
                float x = 0.0f;
                if (r.num(&m.second, f + ".params." + m.first, x)) c.params[m.first] = x;
            }
        }
        chain.push_back(std::move(c));
    }
}

void read_neural(Reader& r, const Value* v, std::optional<NeuralAsset>& out) {
    if (!v) return;
    if (!r.object(v, "neural", {"sha256", "role"}, {"eco_sha256"})) return;
    NeuralAsset n;
    r.str(*v, "sha256", "neural", n.sha256);
    if (const Value* role = v->find("role")) {
        if (!role->is_string() || !neural_role_from(role->text(), n.role))
            r.fail("neural.role", "unknown role");
    }
    if (v->find("eco_sha256")) {
        std::string eco;
        r.str(*v, "eco_sha256", "neural", eco);
        n.eco_sha256 = eco;
    }
    out = n;
}

void read_targets(Reader& r, const Value* v, Targets& t) {
    if (!r.object(v, "targets", {"curve", "curve_tolerance_db", "metrics"})) return;
    const Value* curve = v->find("curve");
    if (curve && !curve->is_array()) r.fail("targets.curve", "not an array");
    if (curve && curve->is_array()) {
        for (std::size_t i = 0; i < curve->items().size(); ++i) {
            const Value& pt = curve->items()[i];
            const std::string f = "targets.curve[" + std::to_string(i) + "]";
            if (!pt.is_array() || pt.items().size() != 2) {
                r.fail(f, "not a [hz, db] pair");
                continue;
            }
            CurvePoint cp;
            if (r.num(&pt.items()[0], f, cp.hz) && r.num(&pt.items()[1], f, cp.db))
                t.curve.push_back(cp);
        }
    }
    if (v->find("curve_tolerance_db"))
        r.num(v->find("curve_tolerance_db"), "targets.curve_tolerance_db",
              t.curve_tolerance_db);
    const Value* metrics = v->find("metrics");
    if (metrics && !metrics->is_object()) r.fail("targets.metrics", "not an object");
    if (metrics && metrics->is_object()) {
        for (const auto& m : metrics->members()) {
            const std::string f = "targets.metrics." + m.first;
            if (!r.object(&m.second, f, {"value", "tolerance"})) continue;
            Metric x;
            if (m.second.find("value") && m.second.find("tolerance") &&
                r.num(m.second.find("value"), f + ".value", x.value) &&
                r.num(m.second.find("tolerance"), f + ".tolerance", x.tolerance))
                t.metrics[m.first] = x;
        }
    }
}

void read_provenance(Reader& r, const Value* v, Provenance& p) {
    if (!r.object(v, "provenance", {"source", "created", "generator"})) return;
    if (const Value* s = v->find("source")) {
        if (!s->is_string() || !source_from(s->text(), p.source))
            r.fail("provenance.source", "unknown source");
    }
    r.str(*v, "created", "provenance", p.created);
    const Value* g = v->find("generator");
    if (!g || !r.object(g, "provenance.generator", {"tool", "version", "seed", "recipe"}))
        return;
    r.str(*g, "tool", "provenance.generator", p.generator.tool);
    r.str(*g, "version", "provenance.generator", p.generator.version);
    if (g->find("seed")) r.integer(g->find("seed"), "provenance.generator.seed", p.generator.seed);
    r.str(*g, "recipe", "provenance.generator", p.generator.recipe);
}

void read_licence(Reader& r, const Value* v, Licence& l) {
    if (!r.object(v, "licence", {"spdx", "attribution", "non_commercial"})) return;
    r.str(*v, "spdx", "licence", l.spdx);
    r.str(*v, "attribution", "licence", l.attribution);
    if (const Value* nc = v->find("non_commercial")) {
        if (!nc->is_bool()) r.fail("licence.non_commercial", "not a boolean");
        else l.non_commercial = nc->as_bool();
    }
}

// The version check comes first: a newer file must say "newer version", not
// a list of unknown keys it may legitimately have.
bool check_format(Reader& r, const Value& doc) {
    const Value* f = doc.find("format");
    if (!f || !f->is_string()) {
        r.fail("format", f ? "not a string" : "missing");
        return false;
    }
    if (f->text() == kFormat) return true;
    const std::string prefix = kFormatPrefix;
    if (f->text().compare(0, prefix.size(), prefix) == 0)
        r.fail("format", "newer or unknown version " + f->text() + "; this build reads " + kFormat);
    else
        r.fail("format", "not a Sonora preset");
    return false;
}

}  // namespace

bool parse_preset(std::string_view bytes, Preset& out, Errors& errors) {
    const std::size_t before = errors.size();
    if (bytes.size() > kMaxFileBytes) {
        errors.push_back({"", "file larger than 256 KB"});
        return false;
    }
    json::Value doc;
    json::Error jerr;
    json::Limits limits;
    limits.max_input_bytes = kMaxFileBytes;
    limits.max_depth = 16;
    if (!json::parse(bytes, doc, jerr, limits)) {
        errors.push_back({"", "malformed JSON at line " + std::to_string(jerr.line) + ": " +
                                  jerr.message});
        return false;
    }
    Reader r(errors);
    if (!doc.is_object()) {
        r.fail("", "not an object");
        return false;
    }
    if (!check_format(r, doc)) return false;
    r.object(&doc, "",
             {"format", "sha256", "family", "name", "notes", "style", "chain", "targets",
              "provenance", "licence"},
             {"neural"});
    Preset p;
    if (const Value* fam = doc.find("family")) {
        if (!fam->is_string() || !family_from(fam->text(), p.family))
            r.fail("family", "unknown family");
    }
    r.str(doc, "name", "", p.name);
    r.str(doc, "notes", "", p.notes);
    read_style(r, doc.find("style"), p.style);
    read_chain(r, doc.find("chain"), p.chain);
    read_neural(r, doc.find("neural"), p.neural);
    read_targets(r, doc.find("targets"), p.targets);
    read_provenance(r, doc.find("provenance"), p.provenance);
    read_licence(r, doc.find("licence"), p.licence);
    std::string stored;
    r.str(doc, "sha256", "", stored);
    if (errors.size() != before) return false;
    // Over the canonical form, so the check holds whatever spacing the file
    // has, and catches any edit to a value.
    if (content_sha256(p) != stored) {
        r.fail("sha256", "does not match the content (edited or damaged file)");
        return false;
    }
    out = std::move(p);
    return true;
}

}  // namespace sonora::presets

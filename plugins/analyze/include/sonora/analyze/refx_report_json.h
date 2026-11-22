// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora.refx/1` to and from strict JSON (ADR-0339 §2), and the privacy
// gate on what may leave the machine (ADR-0339 §privacy). The parser refuses
// unknown or missing keys, non-finite numbers, unknown enum names, a sha256
// that is not 64 lowercase hex digits, and a stem graded Exact. The agent
// payload builder refuses any key that could carry a path or audio, at any
// depth, so a later field cannot leak one by accident. Offline only.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/refx_report.h"
#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

namespace refx_json_detail {

using json::Value;
using tonematch_json::num;
constexpr const char* kDoc = "refx report";

inline Value params_json(const std::vector<RefxParam>& ps) {
    Value a = Value::array();
    for (const auto& p : ps) {
        Value o = Value::object();
        o.set("id", Value::string(p.id));
        o.set("value", num(p.value));
        a.push(std::move(o));
    }
    return a;
}

inline bool parse_params(const Value* v, std::vector<RefxParam>& out, std::string& error) {
    namespace tj = tonematch_json;
    if (!v || !v->is_array()) {
        error = std::string(kDoc) + ": 'params' missing or not an array";
        return false;
    }
    out.clear();
    for (const auto& item : v->items()) {
        RefxParam p;
        if (!tj::keys_ok(item, {"id", "value"}, {"id", "value"}, kDoc, error) ||
            !tj::read_string(item, "id", p.id, kDoc, error) || !tj::read_double(item, "value", p.value, kDoc, error))
            return false;
        if (p.id.empty()) {
            error = std::string(kDoc) + ": a param has an empty id";
            return false;
        }
        out.push_back(std::move(p));
    }
    return true;
}

inline const Value* array_at(const Value& obj, const char* key, std::string& error) {
    const Value* v = obj.find(key);
    if (!v || !v->is_array()) {
        error = std::string(kDoc) + ": '" + key + "' missing or not an array";
        return nullptr;
    }
    return v;
}

inline bool is_sha256(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

inline bool bad(std::string& error, const std::string& what) {
    error = std::string(kDoc) + ": " + what;
    return false;
}

inline bool parse_reference(const Value& v, RefxReference& r, std::string& error) {
    namespace tj = tonematch_json;
    if (!tj::keys_ok(v, {"sha256", "duration_s", "sample_rate", "tempo_bpm"},
                     {"sha256", "duration_s", "sample_rate", "tempo_bpm"}, kDoc, error) ||
        !tj::read_string(v, "sha256", r.sha256, kDoc, error) ||
        !tj::read_double(v, "duration_s", r.duration_s, kDoc, error) ||
        !tj::read_double(v, "sample_rate", r.sample_rate, kDoc, error) ||
        !tj::read_double(v, "tempo_bpm", r.tempo_bpm, kDoc, error))
        return false;
    if (!is_sha256(r.sha256)) return bad(error, "reference sha256 is not 64 lowercase hex digits");
    if (r.duration_s <= 0.0 || r.sample_rate <= 0.0 || r.tempo_bpm < 0.0)
        return bad(error, "reference duration, rate or tempo out of range");
    return true;
}

inline bool parse_separation(const Value& v, RefxSeparation& s, std::string& error) {
    namespace tj = tonematch_json;
    if (!tj::keys_ok(v, {"model", "non_commercial", "stems"}, {"model", "non_commercial", "stems"}, kDoc, error) ||
        !tj::read_string(v, "model", s.model, kDoc, error) ||
        !tj::read_bool(v, "non_commercial", s.non_commercial, kDoc, error))
        return false;
    const Value* stems = array_at(v, "stems", error);
    if (!stems) return false;
    for (const auto& item : stems->items()) {
        RefxSeparatedStem st;
        if (!tj::keys_ok(item, {"name", "leak_db", "confidence"}, {"name", "leak_db", "confidence"}, kDoc, error) ||
            !tj::read_string(item, "name", st.name, kDoc, error) ||
            !tj::read_double(item, "leak_db", st.leak_db, kDoc, error) ||
            !tj::read_double(item, "confidence", st.confidence, kDoc, error))
            return false;
        if (st.name.empty() || st.leak_db > 0.0 || st.confidence < 0.0 || st.confidence > 1.0)
            return bad(error, "separated stem name, leak_db or confidence out of range");
        s.stems.push_back(std::move(st));
    }
    return true;
}

inline bool parse_effect(const Value& v, RefxEffect& e, std::string& error) {
    namespace tj = tonematch_json;
    std::string kind, grade, method;
    if (!tj::keys_ok(v, {"kind", "params", "grade", "reason", "method"},
                     {"kind", "params", "grade", "reason", "method"}, kDoc, error) ||
        !tj::read_string(v, "kind", kind, kDoc, error) || !tj::read_string(v, "grade", grade, kDoc, error) ||
        !tj::read_string(v, "reason", e.reason, kDoc, error) || !tj::read_string(v, "method", method, kDoc, error) ||
        !parse_params(v.find("params"), e.params, error))
        return false;
    if (!parse_refx_kind(kind, e.kind) || !parse_refx_grade(grade, e.grade) || !parse_refx_method(method, e.method))
        return bad(error, "unknown kind '" + kind + "', grade '" + grade + "' or method '" + method + "'");
    if (e.grade == RefxGrade::Exact) return bad(error, "an effect estimated from a mix is never graded exact");
    return true;
}

inline bool parse_stem(const Value& v, RefxStem& s, std::string& error) {
    namespace tj = tonematch_json;
    std::string role;
    if (!tj::keys_ok(v, {"role", "effects"}, {"role", "effects"}, kDoc, error) ||
        !tj::read_string(v, "role", role, kDoc, error))
        return false;
    if (!parse_refx_role(role, s.role)) return bad(error, "unknown role '" + role + "'");
    const Value* effects = array_at(v, "effects", error);
    if (!effects) return false;
    for (const auto& item : effects->items()) {
        RefxEffect e;
        if (!parse_effect(item, e, error)) return false;
        s.effects.push_back(std::move(e));
    }
    return true;
}

inline bool parse_chain_step(const Value& v, RefxChainStep& c, std::string& error) {
    namespace tj = tonematch_json;
    std::string role;
    if (!tj::keys_ok(v, {"role", "plugin_id", "params"}, {"role", "plugin_id", "params"}, kDoc, error) ||
        !tj::read_string(v, "role", role, kDoc, error) || !tj::read_string(v, "plugin_id", c.plugin_id, kDoc, error) ||
        !parse_params(v.find("params"), c.params, error))
        return false;
    if (!parse_refx_role(role, c.role) || c.plugin_id.empty())
        return bad(error, "chain step role '" + role + "' unknown or plugin_id empty");
    return true;
}

inline bool parse_search(const Value& v, RefxSearchSummary& s, std::string& error) {
    namespace tj = tonematch_json;
    std::int64_t iterations = 0, seed = 0;
    if (!tj::keys_ok(v, {"distance", "iterations", "time_s", "seed"}, {"distance", "iterations", "time_s", "seed"},
                     kDoc, error) ||
        !tj::read_double(v, "distance", s.distance, kDoc, error) ||
        !tj::read_int(v, "iterations", iterations, kDoc, error) ||
        !tj::read_double(v, "time_s", s.time_s, kDoc, error) || !tj::read_int(v, "seed", seed, kDoc, error))
        return false;
    if (s.distance < 0.0 || s.time_s < 0.0 || iterations < 0 || iterations > 1000000000)
        return bad(error, "search distance, iterations or time out of range");
    s.iterations = static_cast<int>(iterations);
    s.seed = static_cast<long long>(seed);
    return true;
}

// The ADR-0350 amendment: optional, all three keys required when present,
// and never a key beyond them (a `url` here is refused as unknown before the
// privacy gate even sees it).
inline bool parse_source(const Value& v, RefxSource& s, std::string& error) {
    namespace tj = tonematch_json;
    std::string kind, codec, policy;
    if (!tj::keys_ok(v, {"kind", "codec_class", "grade_policy"}, {"kind", "codec_class", "grade_policy"}, kDoc,
                     error) ||
        !tj::read_string(v, "kind", kind, kDoc, error) || !tj::read_string(v, "codec_class", codec, kDoc, error) ||
        !tj::read_string(v, "grade_policy", policy, kDoc, error))
        return false;
    if (!parse_refx_source_kind(kind, s.kind) || !parse_refx_codec_class(codec, s.codec_class) ||
        !parse_refx_grade_policy(policy, s.grade_policy))
        return bad(error, "unknown source kind '" + kind + "', codec_class '" + codec + "' or grade_policy '" +
                              policy + "'");
    if (!refx_source_consistent(s)) return bad(error, "a lossy or online source must use grade_policy lossy_v1");
    return true;
}

inline Value source_json(const RefxSource& s) {
    Value o = Value::object();
    o.set("kind", Value::string(refx_source_kind_name(s.kind)));
    o.set("codec_class", Value::string(refx_codec_class_name(s.codec_class)));
    o.set("grade_policy", Value::string(refx_grade_policy_name(s.grade_policy)));
    return o;
}

}  // namespace refx_json_detail

inline json::Value refx_report_json(const RefxReport& r) {
    using namespace refx_json_detail;
    Value root = Value::object();
    root.set("format", Value::string(kRefxFormat));
    Value ref = Value::object();
    ref.set("sha256", Value::string(r.reference.sha256));
    ref.set("duration_s", num(r.reference.duration_s));
    ref.set("sample_rate", num(r.reference.sample_rate));
    ref.set("tempo_bpm", num(r.reference.tempo_bpm));
    root.set("reference", std::move(ref));
    Value sep = Value::object();
    sep.set("model", Value::string(r.separation.model));
    sep.set("non_commercial", Value::boolean(r.separation.non_commercial));
    Value sep_stems = Value::array();
    for (const auto& s : r.separation.stems) {
        Value o = Value::object();
        o.set("name", Value::string(s.name));
        o.set("leak_db", num(s.leak_db));
        o.set("confidence", num(s.confidence));
        sep_stems.push(std::move(o));
    }
    sep.set("stems", std::move(sep_stems));
    root.set("separation", std::move(sep));
    Value stems = Value::array();
    for (const auto& s : r.stems) {
        Value o = Value::object();
        o.set("role", Value::string(refx_role_name(s.role)));
        Value effects = Value::array();
        for (const auto& e : s.effects) {
            Value eo = Value::object();
            eo.set("kind", Value::string(refx_kind_name(e.kind)));
            eo.set("params", params_json(e.params));
            eo.set("grade", Value::string(refx_grade_name(e.grade)));
            eo.set("reason", Value::string(e.reason));
            eo.set("method", Value::string(refx_method_name(e.method)));
            effects.push(std::move(eo));
        }
        o.set("effects", std::move(effects));
        stems.push(std::move(o));
    }
    root.set("stems", std::move(stems));
    Value chain = Value::array();
    for (const auto& c : r.chain) {
        Value o = Value::object();
        o.set("role", Value::string(refx_role_name(c.role)));
        o.set("plugin_id", Value::string(c.plugin_id));
        o.set("params", params_json(c.params));
        chain.push(std::move(o));
    }
    root.set("chain", std::move(chain));
    Value search = Value::object();
    search.set("distance", num(r.search.distance));
    search.set("iterations", Value::integer(r.search.iterations));
    search.set("time_s", num(r.search.time_s));
    search.set("seed", Value::integer(r.search.seed));
    root.set("search", std::move(search));
    Value unreached = Value::array();
    for (const auto& u : r.unreached) unreached.push(Value::string(u));
    root.set("unreached", std::move(unreached));
    if (r.source) root.set("source", source_json(*r.source));
    return root;
}


inline bool parse_refx_report(std::string_view text, RefxReport& out, std::string& error) {
    using namespace refx_json_detail;
    namespace tj = tonematch_json;
    Value root;
    std::string format;
    RefxReport r;
    if (!tj::parse_root(text, root, kDoc, error) ||
        !tj::keys_ok(root, {"format", "reference", "separation", "stems", "chain", "search", "unreached", "source"},
                     {"format", "reference", "separation", "stems", "chain", "search", "unreached"}, kDoc, error) ||
        !tj::read_string(root, "format", format, kDoc, error))
        return false;
    if (format != kRefxFormat) return bad(error, "format '" + format + "' is not " + kRefxFormat);
    if (!parse_reference(*root.find("reference"), r.reference, error) ||
        !parse_separation(*root.find("separation"), r.separation, error) ||
        !parse_search(*root.find("search"), r.search, error))
        return false;
    const Value* stems = array_at(root, "stems", error);
    const Value* chain = stems ? array_at(root, "chain", error) : nullptr;
    const Value* unreached = chain ? array_at(root, "unreached", error) : nullptr;
    if (!unreached) return false;
    for (const auto& item : stems->items()) {
        RefxStem s;
        if (!parse_stem(item, s, error)) return false;
        r.stems.push_back(std::move(s));
    }
    for (const auto& item : chain->items()) {
        RefxChainStep c;
        if (!parse_chain_step(item, c, error)) return false;
        r.chain.push_back(std::move(c));
    }
    for (const auto& item : unreached->items()) {
        if (!item.is_string() || item.text().empty()) return bad(error, "an unreached entry is not a non-empty string");
        r.unreached.push_back(item.text());
    }
    if (const Value* src = root.find("source")) {
        RefxSource s;
        if (!parse_source(*src, s, error)) return false;
        r.source = s;
    }
    out = std::move(r);
    return true;
}

namespace refx_json_detail {

inline char lower_ascii(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }

// A key is split into lower-case tokens at every non-alphanumeric character
// and at every lower-to-upper camel boundary, so `filePath`, `Audio_Data` and
// `sourceURL` are caught while `profile` or `sample_rate` are not.
inline std::vector<std::string> key_tokens(const std::string& key) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&] {
        if (!cur.empty()) out.push_back(std::move(cur));
        cur.clear();
    };
    for (std::size_t i = 0; i < key.size(); ++i) {
        const char c = key[i];
        const bool upper = c >= 'A' && c <= 'Z';
        const bool alnum = upper || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!alnum) {
            flush();
            continue;
        }
        const bool prev_lower = i > 0 && key[i - 1] >= 'a' && key[i - 1] <= 'z';
        if (upper && prev_lower) flush();
        cur.push_back(lower_ascii(c));
    }
    flush();
    return out;
}

// A word that starts like a location: absolute POSIX path, home path,
// drive letter, UNC, or anything with a scheme.
inline bool word_looks_like_location(const std::string& w) {
    if (w.find("://") != std::string::npos) return true;
    if (w.size() >= 2 && w[0] == '~' && (w[1] == '/' || w[1] == '\\')) return true;
    if (w.size() >= 2 && w[0] == '\\' && w[1] == '\\') return true;
    if (w.size() >= 3 && ((w[0] >= 'a' && w[0] <= 'z') || (w[0] >= 'A' && w[0] <= 'Z')) && w[1] == ':' &&
        (w[2] == '/' || w[2] == '\\'))
        return true;
    // "/home/x", "/tmp/a.wav"; a lone "/" or "and/or" is not a path.
    return w.size() >= 3 && w[0] == '/' && w.find('/', 1) != std::string::npos;
}

}  // namespace refx_json_detail

// Keys that could carry a location or the audio itself. Refused anywhere in
// an agent payload (ADR-0339 §privacy), whatever the report grows later.
// Matched per token, case-insensitively (ADR-0339 amendment, PR-1).
inline bool refx_payload_key_forbidden(const std::string& key) {
    for (const std::string& t : refx_json_detail::key_tokens(key))
        for (const char* k : {"path", "paths", "file", "files", "filename", "audio", "samples", "pcm", "url", "uri",
                              "directory"})
            if (t == k) return true;
    return false;
}

// A string value that is itself a path or URL (an absolute path pasted into
// a `reason` or an `unreached` line leaks as surely as a `path` key).
inline bool refx_payload_value_forbidden(const std::string& text) {
    std::string word;
    auto hit = [&] {
        const bool bad = !word.empty() && refx_json_detail::word_looks_like_location(word);
        word.clear();
        return bad;
    };
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '"' || c == '\'' || c == '(' || c == ',') {
            if (hit()) return true;
        } else {
            word.push_back(c);
        }
    }
    return hit();
}

inline bool refx_payload_check(const json::Value& v, std::string& error) {
    if (v.is_object()) {
        for (const auto& m : v.members()) {
            if (refx_payload_key_forbidden(m.first)) {
                error = "refx payload: field '" + m.first + "' may carry a path or audio and is refused";
                return false;
            }
            if (!refx_payload_check(m.second, error)) return false;
        }
    } else if (v.is_array()) {
        for (const auto& item : v.items())
            if (!refx_payload_check(item, error)) return false;
    } else if (v.is_string() && refx_payload_value_forbidden(v.text())) {
        error = "refx payload: a string value looks like a path or URL and is refused";
        return false;
    }
    return true;
}

// Writes the report only if it is one the parser would accept and the privacy
// gate would let leave: a producer cannot emit a document the consumers then
// refuse (a stem graded Exact, a bad sha256, a path in a reason).
inline bool write_refx_report(const RefxReport& r, std::string& out, std::string& error) {
    const json::Value v = refx_report_json(r);
    std::string text;
    if (!json::write(v, text, error)) return false;
    RefxReport check;
    if (!parse_refx_report(text, check, error) || !refx_payload_check(v, error)) return false;
    out = std::move(text);
    return true;
}

// The only thing the local agent receives about a reference: the report's
// numbers, checked by the privacy gate first.
inline bool build_refx_agent_payload(const json::Value& report, std::string& out, std::string& error) {
    if (!refx_payload_check(report, error)) return false;
    return json::write(report, out, error);
}

}  // namespace sonora::analyze

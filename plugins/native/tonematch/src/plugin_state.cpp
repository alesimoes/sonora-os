// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin state's JSON (plugin_state.h, ADR-0323 §3). Message thread
// only: allocates; never throws; every refusal is listed.
#include "sonora/tonematch/plugin_state.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

#include "sonora/json/json.h"

namespace sonora::tonematch {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;

// Ranges: plan ai.tone_match_neural §1.2 step 8. Gate at -96 dB is "off".
const std::array<ParamSpec, kParamCount> kSpecs = {{
    {"input_db", -24.0f, 24.0f, 0.0f, false},
    {"gate_threshold_db", -96.0f, 0.0f, -96.0f, false},
    {"model_variant", 0.0f, 2.0f, 0.0f, true},
    {"cab_ir", 0.0f, 1.0f, 0.0f, true},
    {"eq_low_db", -12.0f, 12.0f, 0.0f, false},
    {"eq_low_mid_db", -12.0f, 12.0f, 0.0f, false},
    {"eq_high_mid_db", -12.0f, 12.0f, 0.0f, false},
    {"eq_high_db", -12.0f, 12.0f, 0.0f, false},
    {"output_db", -24.0f, 12.0f, 0.0f, false},
    {"mix", 0.0f, 1.0f, 1.0f, false},
}};

const std::string* string_field(const Value& o, const char* key, Refusals& r, bool required) {
    const Value* v = o.find(key);
    if (v == nullptr) {
        if (required) r.push_back(std::string("model: missing ") + key);
        return nullptr;
    }
    if (!v->is_string()) {
        r.push_back(std::string("model: ") + key + " is not a string");
        return nullptr;
    }
    return &v->text();
}

void read_model(const Value& m, PluginState& out, Refusals& r) {
    if (!m.is_object()) {
        r.push_back("model is not an object");
        return;
    }
    for (const auto& kv : m.members())
        if (kv.first != "sha256" && kv.first != "path" && kv.first != "architecture" &&
            kv.first != "eco_sha256" && kv.first != "eco_path")
            r.push_back("model: unknown key " + kv.first);
    if (const std::string* s = string_field(m, "sha256", r, true)) out.model.sha256 = *s;
    if (const std::string* s = string_field(m, "path", r, true)) out.model.relative_path = *s;
    if (const std::string* s = string_field(m, "architecture", r, true))
        if (!parse_architecture(*s, out.model.architecture))
            r.push_back("model: unknown architecture " + *s);
    if (const std::string* s = string_field(m, "eco_sha256", r, false)) out.model.eco_sha256 = *s;
    if (const std::string* s = string_field(m, "eco_path", r, false)) out.model.eco_relative_path = *s;
    for (std::string& e : validate_asset(out.model)) r.push_back("model: " + e);
    out.has_model = true;
}

void read_params(const Value& p, PluginState& out, Refusals& r) {
    if (!p.is_object()) {
        r.push_back("params is not an object");
        return;
    }
    for (const auto& kv : p.members()) {
        std::size_t i = 0;
        while (i < kParamCount && kv.first != kSpecs[i].id) ++i;
        if (i == kParamCount) {
            r.push_back("params: unknown " + kv.first);
            continue;
        }
        float f = 0.0f;
        if (!kv.second.is_number() || !kv.second.to_float(f) || !std::isfinite(f)) {
            r.push_back("params: " + kv.first + " is not a finite number");
            continue;
        }
        const ParamSpec& sp = kSpecs[i];
        if (f < sp.min || f > sp.max) {
            r.push_back("params: " + kv.first + " out of range");
            continue;
        }
        if (sp.stepped && f != std::floor(f)) {
            r.push_back("params: " + kv.first + " is not an integer");
            continue;
        }
        out.params[i] = f;
    }
}

}  // namespace

const std::array<ParamSpec, kParamCount>& param_specs() noexcept { return kSpecs; }
const ParamSpec& spec(Param p) noexcept { return kSpecs[static_cast<std::size_t>(p)]; }

PluginState default_state() {
    PluginState s;
    for (std::size_t i = 0; i < kParamCount; ++i) s.params[i] = kSpecs[i].def;
    return s;
}

std::vector<std::string> parse_state(std::string_view text, PluginState& out) {
    Refusals r;
    out = default_state();
    Value root;
    json::Error err;
    if (!json::parse(text, root, err)) {
        r.push_back("state is not valid JSON: " + err.message);
        return r;
    }
    if (!root.is_object()) {
        r.push_back("state is not an object");
        return r;
    }
    const Value* ver = root.find("version");
    std::int64_t v = 0;
    if (ver == nullptr || !ver->is_number() || !ver->to_int64(v))
        r.push_back("state: missing or non-integer version");
    else if (v < 1 || v > kStateVersion)
        r.push_back("state: unsupported version " + std::to_string(v));
    for (const auto& kv : root.members())
        if (kv.first != "version" && kv.first != "model" && kv.first != "params")
            r.push_back("state: unknown key " + kv.first);
    if (const Value* m = root.find("model")) read_model(*m, out, r);
    if (const Value* p = root.find("params")) read_params(*p, out, r);
    if (!r.empty()) out = default_state();
    return r;
}

std::string format_state(const PluginState& s) {
    Value root = Value::object();
    root.set("version", Value::integer(kStateVersion));
    if (s.has_model) {
        Value m = Value::object();
        m.set("sha256", Value::string(s.model.sha256));
        m.set("path", Value::string(s.model.relative_path));
        m.set("architecture", Value::string(architecture_name(s.model.architecture)));
        if (!s.model.eco_sha256.empty()) {
            m.set("eco_sha256", Value::string(s.model.eco_sha256));
            m.set("eco_path", Value::string(s.model.eco_relative_path));
        }
        root.set("model", std::move(m));
    }
    Value p = Value::object();
    for (std::size_t i = 0; i < kParamCount; ++i)
        p.set(kSpecs[i].id, Value::number_float(s.params[i]));
    root.set("params", std::move(p));
    std::string out, error;
    if (!json::write(root, out, error)) return {};  // only a non-finite param; parse refuses those
    return out;
}

bool operator==(const PluginState& a, const PluginState& b) {
    if (a.has_model != b.has_model || a.params != b.params) return false;
    return !a.has_model || a.model == b.model;
}

}  // namespace sonora::tonematch

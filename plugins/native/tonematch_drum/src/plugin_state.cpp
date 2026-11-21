// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's state JSON and stage status (plugin_state.h, ADR-0325
// §3). Message thread only: allocates; never throws.
#include "sonora/tonematch_drum/plugin_state.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>

#include "sonora/json/json.h"

namespace sonora::tonematch_drum {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;

// Ranges follow the natives the Shape stage takes after (gate, transient,
// compressor, eq, saturator descriptors) so a CMA-ES warm start
// (ADR-0326 §2) maps one to one. Bell defaults spread over a drum's bands.
const std::array<ParamSpec, kParamCount> kSpecs = {{
    {"input_db", -24.0f, 24.0f, 0.0f, false},
    {"shape_amount", 0.0f, 1.0f, 1.0f, false},
    {"gate_threshold_db", -96.0f, 0.0f, -96.0f, false},
    {"gate_range_db", -80.0f, 0.0f, -80.0f, false},
    {"gate_release_ms", 1.0f, 2000.0f, 100.0f, false},
    {"transient_attack_db", -15.0f, 15.0f, 0.0f, false},
    {"transient_sustain_db", -15.0f, 15.0f, 0.0f, false},
    {"comp_threshold_db", -60.0f, 0.0f, 0.0f, false},
    {"comp_ratio", 1.0f, 20.0f, 1.0f, false},
    {"comp_attack_ms", 0.05f, 300.0f, 10.0f, false},
    {"comp_release_ms", 5.0f, 3000.0f, 150.0f, false},
    {"eq1_freq_hz", 20.0f, 20000.0f, 60.0f, false},
    {"eq1_gain_db", -18.0f, 18.0f, 0.0f, false},
    {"eq2_freq_hz", 20.0f, 20000.0f, 400.0f, false},
    {"eq2_gain_db", -18.0f, 18.0f, 0.0f, false},
    {"eq3_freq_hz", 20.0f, 20000.0f, 2500.0f, false},
    {"eq3_gain_db", -18.0f, 18.0f, 0.0f, false},
    {"eq4_freq_hz", 20.0f, 20000.0f, 8000.0f, false},
    {"eq4_gain_db", -18.0f, 18.0f, 0.0f, false},
    {"sat_drive_db", 0.0f, 36.0f, 0.0f, false},
    {"timbre_variant", 0.0f, 3.0f, 1.0f, true},
    {"voice_blend", 0.0f, 1.0f, 0.0f, false},
    {"voice_sensitivity", 0.0f, 1.0f, 0.5f, false},
    {"voice_delay_ms", -5.0f, 5.0f, 0.0f, false},
    {"voice_polarity", 0.0f, 1.0f, 0.0f, true},
    {"aligned", 0.0f, 1.0f, 0.0f, true},
    {"trim_low_db", -12.0f, 12.0f, 0.0f, false},
    {"trim_low_mid_db", -12.0f, 12.0f, 0.0f, false},
    {"trim_high_mid_db", -12.0f, 12.0f, 0.0f, false},
    {"trim_high_db", -12.0f, 12.0f, 0.0f, false},
    {"output_db", -24.0f, 12.0f, 0.0f, false},
    {"mix", 0.0f, 1.0f, 1.0f, false},
}};

void unknown_keys(const Value& o, std::initializer_list<const char*> known, const char* where, Refusals& r) {
    for (const auto& kv : o.members()) {
        bool ok = false;
        for (const char* k : known) ok = ok || kv.first == k;
        if (!ok) r.push_back(std::string(where) + ": unknown key " + kv.first);
    }
}

void get_string(const Value& o, const char* key, std::string& out, const char* where, Refusals& r, bool required) {
    const Value* v = o.find(key);
    if (v == nullptr) {
        if (required) r.push_back(std::string(where) + ": missing " + key);
    } else if (!v->is_string()) {
        r.push_back(std::string(where) + ": " + key + " is not a string");
    } else {
        out = v->text();
    }
}

void read_timbre(const Value& m, PluginState& out, Refusals& r) {
    if (!m.is_object()) {
        r.push_back("timbre is not an object");
        return;
    }
    unknown_keys(m, {"sha256", "path", "architecture", "eco_sha256", "eco_path"}, "timbre", r);
    get_string(m, "sha256", out.timbre.sha256, "timbre", r, true);
    get_string(m, "path", out.timbre.relative_path, "timbre", r, true);
    std::string arch;
    get_string(m, "architecture", arch, "timbre", r, true);
    if (!arch.empty() && !tonematch::parse_architecture(arch, out.timbre.architecture))
        r.push_back("timbre: unknown architecture " + arch);
    get_string(m, "eco_sha256", out.timbre.eco_sha256, "timbre", r, false);
    get_string(m, "eco_path", out.timbre.eco_relative_path, "timbre", r, false);
    for (std::string& e : tonematch::validate_asset(out.timbre)) r.push_back("timbre: " + e);
    out.has_timbre = true;
}

void read_voice(const Value& m, PluginState& out, Refusals& r) {
    if (!m.is_object()) {
        r.push_back("voice is not an object");
        return;
    }
    unknown_keys(m, {"sha256", "path", "wav_sha256", "wav_path"}, "voice", r);
    get_string(m, "sha256", out.voice.sha256, "voice", r, true);
    get_string(m, "path", out.voice.relative_path, "voice", r, true);
    get_string(m, "wav_sha256", out.voice.wav_sha256, "voice", r, true);
    get_string(m, "wav_path", out.voice.wav_relative_path, "voice", r, true);
    for (std::string& e : validate_voice_asset(out.voice)) r.push_back(std::move(e));
    out.has_voice = true;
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
        const ParamSpec& sp = kSpecs[i];
        if (!kv.second.is_number() || !kv.second.to_float(f) || !std::isfinite(f))
            r.push_back("params: " + kv.first + " is not a finite number");
        else if (f < sp.min || f > sp.max)
            r.push_back("params: " + kv.first + " out of range");
        else if (sp.stepped && f != std::floor(f))
            r.push_back("params: " + kv.first + " is not an integer");
        else
            out.params[i] = f;
    }
}

}  // namespace

const std::array<ParamSpec, kParamCount>& param_specs() noexcept { return kSpecs; }
const ParamSpec& spec(Param p) noexcept { return kSpecs[static_cast<std::size_t>(p)]; }

PluginState default_state(DrumClass cls) {
    PluginState s;
    s.cls = cls;
    for (std::size_t i = 0; i < kParamCount; ++i) s.params[i] = kSpecs[i].def;
    return s;
}

std::vector<std::string> parse_state(std::string_view text, PluginState& out) {
    Refusals r;
    out = default_state();
    Value root;
    json::Error err;
    if (!json::parse(text, root, err)) return {"state is not valid JSON: " + err.message};
    if (!root.is_object()) return {"state is not an object"};
    const Value* ver = root.find("version");
    std::int64_t v = 0;
    if (ver == nullptr || !ver->is_number() || !ver->to_int64(v))
        r.push_back("state: missing or non-integer version");
    else if (v < 1 || v > kStateVersion)
        r.push_back("state: unsupported version " + std::to_string(v));
    unknown_keys(root, {"version", "class", "timbre", "voice", "params"}, "state", r);
    std::string cls;
    get_string(root, "class", cls, "state", r, true);
    if (!cls.empty() && !parse_drum_class(cls, out.cls)) r.push_back("state: class must be kick or snare");
    if (const Value* m = root.find("timbre")) read_timbre(*m, out, r);
    if (const Value* m = root.find("voice")) read_voice(*m, out, r);
    if (const Value* p = root.find("params")) read_params(*p, out, r);
    // A blend with nothing to blend is a state that cannot be what the
    // owner heard: refuse it rather than silently play 0 %.
    if (!out.has_voice && out.at(Param::VoiceBlend) > 0.0f) r.push_back("state: voice_blend > 0 without a voice");
    if (!r.empty()) out = default_state();
    return r;
}

std::string format_state(const PluginState& s) {
    Value root = Value::object();
    root.set("version", Value::integer(kStateVersion));
    root.set("class", Value::string(drum_class_name(s.cls)));
    if (s.has_timbre) {
        Value m = Value::object();
        m.set("sha256", Value::string(s.timbre.sha256));
        m.set("path", Value::string(s.timbre.relative_path));
        m.set("architecture", Value::string(tonematch::architecture_name(s.timbre.architecture)));
        if (!s.timbre.eco_sha256.empty()) {
            m.set("eco_sha256", Value::string(s.timbre.eco_sha256));
            m.set("eco_path", Value::string(s.timbre.eco_relative_path));
        }
        root.set("timbre", std::move(m));
    }
    if (s.has_voice) {
        Value m = Value::object();
        m.set("sha256", Value::string(s.voice.sha256));
        m.set("path", Value::string(s.voice.relative_path));
        m.set("wav_sha256", Value::string(s.voice.wav_sha256));
        m.set("wav_path", Value::string(s.voice.wav_relative_path));
        root.set("voice", std::move(m));
    }
    Value p = Value::object();
    for (std::size_t i = 0; i < kParamCount; ++i) p.set(kSpecs[i].id, Value::number_float(s.params[i]));
    root.set("params", std::move(p));
    std::string out, error;
    if (!json::write(root, out, error)) return {};  // only a non-finite param; parse refuses those
    return out;
}

bool operator==(const PluginState& a, const PluginState& b) {
    if (a.cls != b.cls || a.has_timbre != b.has_timbre || a.has_voice != b.has_voice || a.params != b.params)
        return false;
    return (!a.has_timbre || a.timbre == b.timbre) && (!a.has_voice || a.voice == b.voice);
}

long latency_samples(const PluginState& s, double sample_rate) noexcept {
    if (s.at(Param::Aligned) < 0.5f || !(sample_rate > 0.0)) return 0;
    return std::lround(kAlignedLookaheadMs * 1e-3 * sample_rate);
}

const char* stage_name(Stage s) noexcept {
    switch (s) {
    case Stage::Shape: return "shape";
    case Stage::Timbre: return "timbre";
    case Stage::Voice: return "voice";
    }
    return "shape";
}

std::vector<StageStatus> stage_report(const PluginState& s, bool voice_available) {
    std::vector<StageStatus> out(3);
    out[0].stage = Stage::Shape;
    out[0].active = s.at(Param::ShapeAmount) > 0.0f;
    if (!out[0].active) out[0].reason = "Shape amount is 0";
    out[1].stage = Stage::Timbre;
    out[1].active = s.has_timbre && s.at(Param::TimbreVariant) >= 1.0f;
    if (!s.has_timbre) out[1].reason = "no Timbre model: run Match";
    else if (!out[1].active) out[1].reason = "Timbre switched off";
    out[2].stage = Stage::Voice;
    out[2].active = voice_available && s.has_voice && s.at(Param::VoiceBlend) > 0.0f;
    if (!voice_available) out[2].reason = "Voice is not available in this version (owner decision pending)";
    else if (!s.has_voice) out[2].reason = "no Voice fitted";
    else if (!out[2].active) out[2].reason = "Voice blend is 0 %";
    return out;
}

}  // namespace sonora::tonematch_drum

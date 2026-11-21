// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Voice asset's JSON and checks (voice_asset.h, ADR-0325 §2). Control
// thread only; never throws; every refusal is listed.
#include "sonora/tonematch_drum/voice_asset.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>

#include "sonora/json/json.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::tonematch_drum {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;

void unknown_keys(const Value& o, std::initializer_list<const char*> known, const char* where, Refusals& r) {
    for (const auto& kv : o.members()) {
        bool ok = false;
        for (const char* k : known) ok = ok || kv.first == k;
        if (!ok) r.push_back(std::string(where) + ": unknown key " + kv.first);
    }
}

void get_float(const Value& o, const char* key, float& out, const char* where, Refusals& r) {
    const Value* v = o.find(key);
    if (v == nullptr || !v->is_number() || !v->to_float(out) || !std::isfinite(out))
        r.push_back(std::string(where) + ": " + key + " missing or not a finite number");
}

bool object_at(const Value& root, const char* key, Refusals& r, const Value*& out) {
    out = root.find(key);
    if (out == nullptr || !out->is_object()) {
        r.push_back(std::string("voice: ") + key + " missing or not an object");
        return false;
    }
    return true;
}

void read_modes(const Value& root, VoiceParams& out, Refusals& r) {
    const Value* modes = root.find("modes");
    if (modes == nullptr || !modes->is_array()) {
        r.push_back("voice: modes missing or not an array");
        return;
    }
    for (const Value& m : modes->items()) {
        if (!m.is_object()) {
            r.push_back("voice: a mode is not an object");
            continue;
        }
        unknown_keys(m, {"freq_hz", "amp", "decay_ms"}, "voice mode", r);
        VoiceMode vm;
        get_float(m, "freq_hz", vm.freq_hz, "voice mode", r);
        get_float(m, "amp", vm.amp, "voice mode", r);
        get_float(m, "decay_ms", vm.decay_ms, "voice mode", r);
        out.modes.push_back(vm);
    }
}

bool in(float x, float lo, float hi) { return x >= lo && x <= hi; }

}  // namespace

std::string voice_json_relative_path(std::string_view sha) {
    if (!tonematch::is_sha256(sha)) return {};
    return std::string(tonematch::kAssetDir) + "/" + std::string(sha) + ".voice.json";
}

std::string voice_wav_relative_path(std::string_view sha) {
    if (!tonematch::is_sha256(sha)) return {};
    return std::string(tonematch::kAssetDir) + "/" + std::string(sha) + ".wav";
}

std::vector<std::string> validate_voice(const VoiceParams& v) {
    Refusals r;
    const float nyquist = static_cast<float>(v.sample_rate) * 0.5f;
    if (v.sample_rate != kVoiceSampleRate) r.push_back("voice: sample_rate must be 48000");
    if (!(v.length_s > 0.0f && v.length_s <= kVoiceMaxLengthS)) r.push_back("voice: length_s outside (0, 1]");
    if (v.modes.empty() || v.modes.size() > kVoiceMaxModes) r.push_back("voice: 1 to 32 modes");
    for (const VoiceMode& m : v.modes) {
        if (!(m.freq_hz > 20.0f && m.freq_hz < nyquist)) r.push_back("voice: mode freq_hz outside (20, nyquist)");
        if (!in(m.amp, 0.0f, 1.0f)) r.push_back("voice: mode amp outside [0, 1]");
        if (!(m.decay_ms > 0.0f && m.decay_ms <= 2000.0f)) r.push_back("voice: mode decay_ms outside (0, 2000]");
    }
    const VoiceNoise& n = v.noise;
    if (!(n.low_hz > 0.0f && n.low_hz < n.high_hz && n.high_hz < nyquist))
        r.push_back("voice: noise band must satisfy 0 < low_hz < high_hz < nyquist");
    if (!in(n.level_db, -96.0f, 0.0f)) r.push_back("voice: noise level_db outside [-96, 0]");
    if (!(n.decay_ms > 0.0f && n.decay_ms <= 2000.0f)) r.push_back("voice: noise decay_ms outside (0, 2000]");
    if (!in(v.transient.level_db, -96.0f, 0.0f)) r.push_back("voice: transient level_db outside [-96, 0]");
    if (!in(v.transient.length_ms, 0.0f, 20.0f)) r.push_back("voice: transient length_ms outside [0, 20]");
    if (!tonematch::is_sha256(v.wav_sha256)) r.push_back("voice: wav_sha256 is not a sha256");
    return r;
}

std::vector<std::string> parse_voice(std::string_view text, VoiceParams& out) {
    Refusals r;
    out = VoiceParams{};
    Value root;
    json::Error err;
    if (!json::parse(text, root, err)) return {"voice is not valid JSON: " + err.message};
    if (!root.is_object()) return {"voice is not an object"};
    unknown_keys(root, {"schema", "class", "sample_rate", "length_s", "modes", "noise", "transient", "wav_sha256"},
                 "voice", r);
    const Value* s = root.find("schema");
    std::int64_t schema = 0;
    if (s == nullptr || !s->is_number() || !s->to_int64(schema) || schema < 1 || schema > kVoiceSchema)
        r.push_back("voice: missing or unsupported schema");
    const Value* c = root.find("class");
    if (c == nullptr || !c->is_string() || !parse_drum_class(c->text(), out.cls))
        r.push_back("voice: class must be kick or snare");
    const Value* sr = root.find("sample_rate");
    std::int64_t rate = 0;
    if (sr == nullptr || !sr->is_number() || !sr->to_int64(rate)) r.push_back("voice: sample_rate missing");
    out.sample_rate = static_cast<int>(rate);
    get_float(root, "length_s", out.length_s, "voice", r);
    read_modes(root, out, r);
    const Value* o = nullptr;
    if (object_at(root, "noise", r, o)) {
        unknown_keys(*o, {"low_hz", "high_hz", "level_db", "decay_ms"}, "voice noise", r);
        get_float(*o, "low_hz", out.noise.low_hz, "voice noise", r);
        get_float(*o, "high_hz", out.noise.high_hz, "voice noise", r);
        get_float(*o, "level_db", out.noise.level_db, "voice noise", r);
        get_float(*o, "decay_ms", out.noise.decay_ms, "voice noise", r);
    }
    if (object_at(root, "transient", r, o)) {
        unknown_keys(*o, {"level_db", "length_ms"}, "voice transient", r);
        get_float(*o, "level_db", out.transient.level_db, "voice transient", r);
        get_float(*o, "length_ms", out.transient.length_ms, "voice transient", r);
    }
    const Value* w = root.find("wav_sha256");
    if (w != nullptr && w->is_string()) out.wav_sha256 = w->text();
    if (r.empty())
        for (std::string& e : validate_voice(out)) r.push_back(std::move(e));
    if (!r.empty()) out = VoiceParams{};
    return r;
}

std::string format_voice(const VoiceParams& v) {
    Value root = Value::object();
    root.set("schema", Value::integer(kVoiceSchema));
    root.set("class", Value::string(drum_class_name(v.cls)));
    root.set("sample_rate", Value::integer(v.sample_rate));
    root.set("length_s", Value::number_float(v.length_s));
    Value modes = Value::array();
    for (const VoiceMode& m : v.modes) {
        Value o = Value::object();
        o.set("freq_hz", Value::number_float(m.freq_hz));
        o.set("amp", Value::number_float(m.amp));
        o.set("decay_ms", Value::number_float(m.decay_ms));
        modes.push(std::move(o));
    }
    root.set("modes", std::move(modes));
    Value n = Value::object();
    n.set("low_hz", Value::number_float(v.noise.low_hz));
    n.set("high_hz", Value::number_float(v.noise.high_hz));
    n.set("level_db", Value::number_float(v.noise.level_db));
    n.set("decay_ms", Value::number_float(v.noise.decay_ms));
    root.set("noise", std::move(n));
    Value t = Value::object();
    t.set("level_db", Value::number_float(v.transient.level_db));
    t.set("length_ms", Value::number_float(v.transient.length_ms));
    root.set("transient", std::move(t));
    root.set("wav_sha256", Value::string(v.wav_sha256));
    std::string out, error;
    if (!json::write(root, out, error)) return {};  // only a non-finite figure; parse refuses those
    return out;
}

bool operator==(const VoiceParams& a, const VoiceParams& b) {
    if (a.cls != b.cls || a.sample_rate != b.sample_rate || a.length_s != b.length_s ||
        a.modes.size() != b.modes.size() || a.wav_sha256 != b.wav_sha256)
        return false;
    for (std::size_t i = 0; i < a.modes.size(); ++i)
        if (a.modes[i].freq_hz != b.modes[i].freq_hz || a.modes[i].amp != b.modes[i].amp ||
            a.modes[i].decay_ms != b.modes[i].decay_ms)
            return false;
    return a.noise.low_hz == b.noise.low_hz && a.noise.high_hz == b.noise.high_hz &&
           a.noise.level_db == b.noise.level_db && a.noise.decay_ms == b.noise.decay_ms &&
           a.transient.level_db == b.transient.level_db && a.transient.length_ms == b.transient.length_ms;
}

std::vector<std::string> validate_voice_asset(const VoiceAsset& a) {
    Refusals r;
    if (!tonematch::is_sha256(a.sha256)) r.push_back("voice: sha256 is not a sha256");
    else if (a.relative_path != voice_json_relative_path(a.sha256))
        r.push_back("voice: path is not the content address of its sha256");
    if (!tonematch::is_sha256(a.wav_sha256)) r.push_back("voice: wav_sha256 is not a sha256");
    else if (a.wav_relative_path != voice_wav_relative_path(a.wav_sha256))
        r.push_back("voice: wav_path is not the content address of its sha256");
    if (!a.sha256.empty() && a.sha256 == a.wav_sha256) r.push_back("voice: parameters and render share a hash");
    return r;
}

bool operator==(const VoiceAsset& a, const VoiceAsset& b) {
    return a.sha256 == b.sha256 && a.relative_path == b.relative_path && a.wav_sha256 == b.wav_sha256 &&
           a.wav_relative_path == b.wav_relative_path;
}

}  // namespace sonora::tonematch_drum

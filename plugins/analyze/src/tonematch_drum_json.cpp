// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drum hit map, trainer arguments and report (hit_features.h,
// tonematch_drum.h; ADR-0325 §1, §5-§6). Offline only; never throws; every
// refusal is listed.
#include <cmath>
#include <cstdint>
#include <utility>

#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/tonematch_drum.h"
#include "sonora/json/json.h"

namespace sonora::analyze {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;
namespace tm = sonora::tonematch;
namespace tmd = sonora::tonematch_drum;

bool drum_class(InstrumentClass c) { return c == InstrumentClass::Kick || c == InstrumentClass::Snare; }

bool parse_text(std::string_view text, Value& root, const char* where, Refusals& r) {
    json::Error err;
    if (!json::parse(text, root, err)) {
        r.push_back(std::string(where) + " is not valid JSON: " + err.message);
        return false;
    }
    if (!root.is_object()) {
        r.push_back(std::string(where) + " is not an object");
        return false;
    }
    return true;
}

void read_class(const Value& o, InstrumentClass& out, const char* where, Refusals& r) {
    const Value* c = o.find("class");
    if (c == nullptr || !c->is_string() || !parse_instrument_class(c->text(), out) || !drum_class(out))
        r.push_back(std::string(where) + ": class must be kick or snare");
}

bool read_number(const Value& o, const char* key, double& out) {
    const Value* v = o.find(key);
    return v != nullptr && v->is_number() && v->to_double(out) && std::isfinite(out);
}

// Floats straight from the lexeme, so a written float reads back bit-exact.
bool read_float(const Value& o, const char* key, float& out) {
    const Value* v = o.find(key);
    return v != nullptr && v->is_number() && v->to_float(out) && std::isfinite(out);
}

void read_hit(const Value& h, HitMap& m, Refusals& r) {
    Hit hit;
    const Value* used = h.is_object() ? h.find("used") : nullptr;
    if (!h.is_object() || !read_float(h, "onset_s", hit.onset_s) || !read_float(h, "peak_db", hit.peak_db) ||
        used == nullptr || !used->is_bool()) {
        r.push_back("hit map: a hit needs onset_s, peak_db and used");
        return;
    }
    for (const auto& kv : h.members())
        if (kv.first != "onset_s" && kv.first != "peak_db" && kv.first != "used" && kv.first != "reason")
            r.push_back("hit map: unknown key " + kv.first);
    hit.used = used->as_bool();
    if (const Value* why = h.find("reason")) {
        if (why->is_string()) hit.reason = why->text();
        else r.push_back("hit map: reason is not a string");
    }
    if (hit.used != hit.reason.empty()) r.push_back("hit map: an unused hit needs a reason, a used one none");
    if (!m.hits.empty() && !(hit.onset_s > m.hits.back().onset_s))
        r.push_back("hit map: onsets must increase");
    if (hit.onset_s < 0.0f) r.push_back("hit map: negative onset");
    m.hits.push_back(std::move(hit));
}

}  // namespace

// ---- hit map -------------------------------------------------------------

std::string format_hit_map(const HitMap& m) {
    Value root = Value::object();
    root.set("schema", Value::integer(kHitMapSchema));
    root.set("class", Value::string(instrument_class_name(m.cls)));
    root.set("window_ms", Value::number_float(m.window_ms));
    Value hits = Value::array();
    for (const Hit& h : m.hits) {
        Value o = Value::object();
        o.set("onset_s", Value::number_float(h.onset_s));
        o.set("peak_db", Value::number_float(h.peak_db));
        o.set("used", Value::boolean(h.used));
        if (!h.used) o.set("reason", Value::string(h.reason));
        hits.push(std::move(o));
    }
    root.set("hits", std::move(hits));
    std::string out, error;
    if (!json::write(root, out, error)) return {};
    return out;
}

std::vector<std::string> parse_hit_map(std::string_view text, HitMap& out) {
    Refusals r;
    out = HitMap{};
    Value root;
    if (!parse_text(text, root, "hit map", r)) return r;
    for (const auto& kv : root.members())
        if (kv.first != "schema" && kv.first != "class" && kv.first != "window_ms" && kv.first != "hits")
            r.push_back("hit map: unknown key " + kv.first);
    double schema = 0.0;
    if (!read_number(root, "schema", schema) || schema != kHitMapSchema) r.push_back("hit map: unsupported schema");
    read_class(root, out.cls, "hit map", r);
    if (!read_float(root, "window_ms", out.window_ms) || !(out.window_ms > 0.0f && out.window_ms <= 1000.0f))
        r.push_back("hit map: window_ms outside (0, 1000]");
    const Value* hits = root.find("hits");
    if (hits == nullptr || !hits->is_array()) r.push_back("hit map: hits missing or not an array");
    else
        for (const Value& h : hits->items()) read_hit(h, out, r);
    if (!r.empty()) out = HitMap{};
    return r;
}

// ---- trainer arguments ---------------------------------------------------

std::vector<std::string> validate_trainer_request(const DrumTrainerRequest& q) {
    Refusals r;
    if (!drum_class(q.cls)) r.push_back("trainer: class must be kick or snare");
    const std::pair<const char*, const std::string*> required[] = {
        {"owner_hits", &q.owner_hits},           {"reference_hits", &q.reference_hits},
        {"owner_audio", &q.owner_audio},         {"reference_audio", &q.reference_audio},
        {"baseline", &q.baseline},               {"out_dir", &q.out_dir}};
    for (const auto& f : required)
        if (f.second->empty()) r.push_back(std::string("trainer: missing ") + f.first);
    const bool capture = q.mode == tm::Mode::Capture;
    if (capture && q.print_audio.empty()) r.push_back("trainer: capture needs the processed print");
    if (!capture && !q.print_audio.empty()) r.push_back("trainer: a print is only for capture");
    if (q.voice && q.mode == tm::Mode::Mix) r.push_back("trainer: Voice needs an isolated or captured reference");
    return r;
}

std::vector<std::string> drum_trainer_args(const DrumTrainerRequest& q) {
    std::vector<std::string> a = {"drumtone",
                                  "--class", instrument_class_name(q.cls),
                                  "--mode", tm::mode_name(q.mode),
                                  "--owner-hits", q.owner_hits,
                                  "--reference-hits", q.reference_hits,
                                  "--owner-audio", q.owner_audio,
                                  "--reference-audio", q.reference_audio};
    if (!q.print_audio.empty()) a.insert(a.end(), {"--print-audio", q.print_audio});
    a.insert(a.end(), {"--baseline", q.baseline, "--voice", q.voice ? "on" : "off", "--budget",
                       q.budget == FitBudget::Best ? "best" : "fast", "--good-enough", q.good_enough ? "on" : "off",
                       "--out", q.out_dir});
    return a;
}

// ---- report --------------------------------------------------------------

std::string format_drum_report(const TonematchDrumReport& rep) {
    Value root;
    Refusals ignored;
    // The neural report is the base object; the drum keys sit beside its own.
    if (!parse_text(format_neural_report(rep.fit), root, "report", ignored)) return {};
    root.set("class", Value::string(instrument_class_name(rep.cls)));
    root.set("hits_used", Value::integer(rep.hits_used));
    root.set("hits_excluded", Value::integer(rep.hits_excluded));
    root.set("voice_enabled", Value::boolean(rep.voice_enabled));
    if (rep.has_voice) {
        Value v = Value::object();
        v.set("sha256", Value::string(rep.voice.sha256));
        v.set("path", Value::string(rep.voice.relative_path));
        v.set("wav_sha256", Value::string(rep.voice.wav_sha256));
        v.set("wav_path", Value::string(rep.voice.wav_relative_path));
        root.set("voice", std::move(v));
    }
    root.set("blend", Value::number_float(rep.blend));
    std::string out, error;
    if (!json::write(root, out, error)) return {};
    return out;
}

std::vector<std::string> parse_drum_report(std::string_view text, TonematchDrumReport& out) {
    out = TonematchDrumReport{};
    Refusals r = parse_neural_report(text, out.fit);
    Value root;
    if (!parse_text(text, root, "report", r)) return r;
    read_class(root, out.cls, "report", r);
    double used = 0.0, excluded = 0.0;
    if (!read_number(root, "hits_used", used) || !read_number(root, "hits_excluded", excluded))
        r.push_back("report: hits_used and hits_excluded are required");
    out.hits_used = static_cast<int>(used);
    out.hits_excluded = static_cast<int>(excluded);
    if (out.hits_used < kMinCleanHits) r.push_back("report: fewer than 4 clean hits");
    if (out.hits_excluded < 0) r.push_back("report: negative hits_excluded");
    const Value* ve = root.find("voice_enabled");
    if (ve == nullptr || !ve->is_bool()) r.push_back("report: voice_enabled missing");
    else out.voice_enabled = ve->as_bool();
    if (const Value* v = root.find("voice")) {
        out.has_voice = true;
        const char* keys[] = {"sha256", "path", "wav_sha256", "wav_path"};
        std::string* dst[] = {&out.voice.sha256, &out.voice.relative_path, &out.voice.wav_sha256,
                              &out.voice.wav_relative_path};
        for (int i = 0; i < 4; ++i) {
            const Value* s = v->is_object() ? v->find(keys[i]) : nullptr;
            if (s != nullptr && s->is_string()) *dst[i] = s->text();
        }
        for (std::string& e : tmd::validate_voice_asset(out.voice)) r.push_back("report: " + e);
        if (!out.voice_enabled) r.push_back("report: a voice in a fit with Voice off");
    }
    if (!read_float(root, "blend", out.blend) || !(out.blend >= 0.0f && out.blend <= 1.0f))
        r.push_back("report: blend outside [0, 1]");
    if (out.blend > 0.0f && !out.has_voice) r.push_back("report: blend > 0 without a voice");
    return r;
}

}  // namespace sonora::analyze

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The JSON form of an AS Guitar Layer document (ADR-0381).
#include <cmath>
#include <initializer_list>
#include <utility>

#include "json_lite.h"
#include "sonora/api/guitar_layer.h"

namespace sonora::api {

namespace {

using json_lite::Value;

// --- writing ---------------------------------------------------------------

struct Writer {
    std::string& o;
    bool first = true;

    void key(const char* k) {
        if (!first) o += ',';
        first = false;
        json_lite::write_string(o, k);
        o += ':';
    }
    void num(const char* k, double v) {
        key(k);
        json_lite::write_number(o, v);
    }
    void text(const char* k, const std::string& v) {
        key(k);
        json_lite::write_string(o, v);
    }
    void flag(const char* k, bool v) {
        key(k);
        o += v ? "true" : "false";
    }
};

void write_note(std::string& o, const LayerNote& n) {
    o += '{';
    Writer w{o};
    w.num("start", static_cast<double>(n.start));
    w.num("end", static_cast<double>(n.end));
    w.key("voices");
    o += '[';
    for (std::size_t i = 0; i < n.voices.size(); ++i) {
        if (i) o += ',';
        o += '{';
        Writer v{o};
        v.num("hz", n.voices[i].hz);
        v.num("semitone", n.voices[i].semitone);
        o += '}';
    }
    o += ']';
    w.text("articulation", layer_articulation_name(n.articulation));
    w.num("confidence", n.confidence);
    w.flag("muted", n.muted);
    w.flag("user_edited", n.user_edited);
    o += '}';
}

void write_settings(std::string& o, const LayerSettings& s) {
    o += '{';
    Writer w{o};
    w.num("level_db", s.level_db);
    w.num("low_cut_hz", s.low_cut_hz);
    w.num("presence_db", s.presence_db);
    w.num("air_db", s.air_db);
    w.num("pluck", s.pluck);
    w.num("decay", s.decay);
    w.text("reference", s.reference);
    w.num("fizz_tolerance_db", s.fizz_tolerance_db);
    w.num("confidence_threshold", s.confidence_threshold);
    o += '}';
}

// --- reading ---------------------------------------------------------------

// An object's members by name; unknown and missing keys are refused.
class Fields {
public:
    Fields(const Value& v, const char* where, std::string& why) : v_(v), where_(where), why_(why) {}

    bool object(std::initializer_list<const char*> known) {
        if (v_.type != Value::Type::Object) return fail("", "is not an object");
        for (const auto& m : v_.members) {
            bool ok = false;
            for (const char* k : known) ok = ok || m.first == k;
            if (!ok) return fail(m.first.c_str(), "is an unknown key");
        }
        return true;
    }
    const Value* get(const char* k, Value::Type t) {
        for (const auto& m : v_.members) {
            if (m.first != k) continue;
            if (m.second.type != t) {
                fail(k, "has the wrong type");
                return nullptr;
            }
            return &m.second;
        }
        fail(k, "is missing");
        return nullptr;
    }
    bool number(const char* k, double& out) {
        const Value* x = get(k, Value::Type::Number);
        return x && (out = x->number, true);
    }
    // A whole number within [lo, hi].
    template <typename Int>
    bool whole(const char* k, Int& out, double lo, double hi) {
        double d = 0.0;
        if (!number(k, d)) return false;
        if (d != std::floor(d) || d < lo || d > hi) return fail(k, "is not a whole number in range");
        out = static_cast<Int>(d);
        return true;
    }
    bool text(const char* k, std::string& out) {
        const Value* x = get(k, Value::Type::String);
        return x && (out = x->text, true);
    }
    bool flag(const char* k, bool& out) {
        const Value* x = get(k, Value::Type::Bool);
        return x && (out = x->boolean, true);
    }
    bool fail(const char* k, const char* what) {
        why_ = std::string(where_) + (*k ? std::string(".") + k : std::string()) + " " + what;
        return false;
    }

private:
    const Value& v_;
    const char* where_;
    std::string& why_;
};

constexpr double kMaxFrames = 9007199254740992.0;   // 2^53: exact in a double

bool read_voice(const Value& v, LayerVoice& out, std::string& why) {
    Fields f(v, "notes[].voices[]", why);
    return f.object({"hz", "semitone"}) && f.number("hz", out.hz) &&
           f.whole("semitone", out.semitone, kMinLayerSemitone, kMaxLayerSemitone);
}

bool read_articulation(Fields& f, LayerArticulation& out) {
    std::string s;
    if (!f.text("articulation", s)) return false;
    if (s == "open") out = LayerArticulation::Open;
    else if (s == "palm_mute") out = LayerArticulation::PalmMute;
    else return f.fail("articulation", "is not open or palm_mute");
    return true;
}

bool read_note(const Value& v, LayerNote& n, std::string& why) {
    Fields f(v, "notes[]", why);
    if (!f.object({"start", "end", "voices", "articulation", "confidence", "muted", "user_edited"}) ||
        !f.whole("start", n.start, 0, kMaxFrames) || !f.whole("end", n.end, 0, kMaxFrames))
        return false;
    const Value* voices = f.get("voices", Value::Type::Array);
    if (!voices) return false;
    if (voices->items.size() > kMaxLayerVoices) return f.fail("voices", "holds more than 4");
    for (const Value& x : voices->items) {
        n.voices.emplace_back();
        if (!read_voice(x, n.voices.back(), why)) return false;
    }
    return read_articulation(f, n.articulation) && f.number("confidence", n.confidence) &&
           f.flag("muted", n.muted) && f.flag("user_edited", n.user_edited);
}

bool read_settings(const Value& v, LayerSettings& s, std::string& why) {
    Fields f(v, "settings", why);
    return f.object({"level_db", "low_cut_hz", "presence_db", "air_db", "pluck", "decay", "reference",
                     "fizz_tolerance_db", "confidence_threshold"}) &&
           f.number("level_db", s.level_db) && f.number("low_cut_hz", s.low_cut_hz) &&
           f.number("presence_db", s.presence_db) && f.number("air_db", s.air_db) && f.number("pluck", s.pluck) &&
           f.number("decay", s.decay) && f.text("reference", s.reference) &&
           f.number("fizz_tolerance_db", s.fizz_tolerance_db) &&
           f.number("confidence_threshold", s.confidence_threshold);
}

bool read_render(const Value& v, LayerRender& r, std::string& why) {
    Fields f(v, "render", why);
    return f.object({"track_name", "audio_file", "sidecar"}) && f.text("track_name", r.track_name) &&
           f.text("audio_file", r.audio_file) && f.text("sidecar", r.sidecar);
}

bool read_notes(Fields& f, std::vector<LayerNote>& out, std::string& why) {
    const Value* notes = f.get("notes", Value::Type::Array);
    if (!notes) return false;
    if (notes->items.size() > kMaxLayerNotes) return f.fail("notes", "holds more than 20000");
    out.reserve(notes->items.size());
    for (const Value& x : notes->items) {
        out.emplace_back();
        if (!read_note(x, out.back(), why)) return false;
    }
    return true;
}

bool read_messages(Fields& f, std::vector<std::string>& out) {
    const Value* m = f.get("messages", Value::Type::Array);
    if (!m) return false;
    if (m->items.size() > kMaxLayerMessages) return f.fail("messages", "holds more than 16");
    for (const Value& x : m->items) {
        if (x.type != Value::Type::String) return f.fail("messages", "holds a non-string");
        out.push_back(x.text);
    }
    return true;
}

}  // namespace

std::string encode_layer_analysis(const LayerAnalysis& a) {
    std::string o = "{";
    Writer w{o};
    w.text("schema", kGuitarLayerSchema);
    w.text("source_name", a.source_name);
    w.num("source_strip", static_cast<double>(a.source_strip));
    w.num("sample_rate", a.sample_rate);
    w.num("length", static_cast<double>(a.length));
    w.num("analysis_version", a.analysis_version);
    w.key("notes");
    o += '[';
    for (std::size_t i = 0; i < a.notes.size(); ++i) {
        if (i) o += ',';
        write_note(o, a.notes[i]);
    }
    o += ']';
    w.key("settings");
    write_settings(o, a.settings);
    w.key("render");
    o += '{';
    Writer r{o};
    r.text("track_name", a.render.track_name);
    r.text("audio_file", a.render.audio_file);
    r.text("sidecar", a.render.sidecar);
    o += '}';
    w.key("messages");
    o += '[';
    for (std::size_t i = 0; i < a.messages.size(); ++i) {
        if (i) o += ',';
        json_lite::write_string(o, a.messages[i]);
    }
    o += "]}";
    return o;
}

bool decode_layer_analysis(const std::string& json, LayerAnalysis& out, std::string& why) {
    Value root;
    if (!json_lite::parse(json, root, why)) return false;
    Fields f(root, "guitar_layer", why);
    if (!f.object({"schema", "source_name", "source_strip", "sample_rate", "length", "analysis_version", "notes",
                   "settings", "render", "messages"}))
        return false;
    std::string schema;
    if (!f.text("schema", schema)) return false;
    if (schema != kGuitarLayerSchema) return f.fail("schema", "is not sonora.guitar_layer/1");
    LayerAnalysis a;
    const Value* settings = nullptr;
    const Value* render = nullptr;
    const bool ok = f.text("source_name", a.source_name) && f.whole("source_strip", a.source_strip, 0, kMaxFrames) &&
                    f.number("sample_rate", a.sample_rate) && f.whole("length", a.length, 0, kMaxFrames) &&
                    f.whole("analysis_version", a.analysis_version, 0, 1e6) && read_notes(f, a.notes, why) &&
                    (settings = f.get("settings", Value::Type::Object)) != nullptr &&
                    read_settings(*settings, a.settings, why) &&
                    (render = f.get("render", Value::Type::Object)) != nullptr &&
                    read_render(*render, a.render, why) && read_messages(f, a.messages) &&
                    validate_layer_analysis(a, why);
    if (!ok) return false;
    out = std::move(a);
    return true;
}

}  // namespace sonora::api

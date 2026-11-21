// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal Glue, panel Harmony (ADR-0313): what the operator asks for - a key,
// up to four voices each a number of scale degrees from the lead - and the
// note segmentation the renderer maps onto that key. The harmony layer is
// the singer's own voice shifted offline (pitch::PitchShifter, ADR-0143);
// no synthetic or converted voice exists anywhere in this contract.
// Major and natural minor only in the MVP. Offline only; allocates.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kHarmonySpecSchema = 1;
constexpr std::size_t kMaxHarmonyVoices = 4;
// Below this the window disables Render until the operator confirms a key.
constexpr double kKeyConfirmBelow = 0.5;
// One octave each way: the "octave down" preset is the widest interval.
constexpr int kMaxDegreeOffset = 7;

enum class ScaleMode { Major, Minor };

inline const char* scale_mode_name(ScaleMode m) noexcept { return m == ScaleMode::Major ? "major" : "minor"; }

inline bool parse_scale_mode(std::string_view s, ScaleMode& out) noexcept {
    if (s == "major") out = ScaleMode::Major;
    else if (s == "minor") out = ScaleMode::Minor;
    else return false;
    return true;
}

struct KeyEstimate {
    int tonic = 0;  // pitch class, 0 = C .. 11 = B
    ScaleMode mode = ScaleMode::Major;
    double confidence = 0.0;  // 0..1
};

inline const std::array<int, 7>& scale_steps(ScaleMode m) {
    static const std::array<int, 7> major = {0, 2, 4, 5, 7, 9, 11};
    static const std::array<int, 7> minor = {0, 2, 3, 5, 7, 8, 10};  // natural minor
    return m == ScaleMode::Major ? major : minor;
}

// The shift in semitones that moves MIDI note `note` by `degree_offset`
// scale degrees of `key`. A note outside the scale has no degree: it gets
// 0 (the voice follows the lead in unison, attenuated by the renderer) and
// `in_scale` false.
inline int degree_shift_semitones(const KeyEstimate& key, int note, int degree_offset, bool& in_scale) {
    const auto& steps = scale_steps(key.mode);
    const int pc = ((note - key.tonic) % 12 + 12) % 12;
    int degree = -1;
    for (int d = 0; d < 7; ++d)
        if (steps[d] == pc) degree = d;
    in_scale = degree >= 0;
    if (!in_scale) return 0;
    const int target = degree + degree_offset;
    const int octave = target >= 0 ? target / 7 : -((-target + 6) / 7);
    return steps[target - 7 * octave] + 12 * octave - steps[degree];
}

struct Humanise {
    double timing_ms = 15.0;     // +- onset jitter, 0..30
    double cents = 8.0;          // +- slow pitch drift, 0..25
    double vibrato_scale = 0.6;  // of the lead's vibrato depth, 0..1.5
};

struct HarmonyVoice {
    int degree_offset = 2;  // scale degrees from the lead, -7..+7
    double level_db = -12.0;  // relative to the lead, -40..0
    double pan = 0.4;          // -1 (left) .. +1 (right)
    Humanise humanise;
    double formant_st = 0.0;  // formant offset, -2..+2; formants are always preserved
    double low_cut_hz = 200.0;  // 20..1000
};

struct HarmonySpec {
    KeyEstimate key;
    bool key_confirmed = false;  // the operator confirmed or overrode the key
    std::uint32_t seed = 0x5eed0313u;  // humanise RNG; same seed, same files
    std::vector<HarmonyVoice> voices;
};

enum class HarmonyPreset { ThirdAboveSixthBelow, ThirdAbove, ThirdsAboveBelow, OctaveDownFifth, UnisonDouble };

// The window's presets (ADR-0313 §2). Default: third above, sixth below.
inline std::vector<HarmonyVoice> harmony_preset(HarmonyPreset p) {
    auto v = [](int deg, double pan) {
        HarmonyVoice h;
        h.degree_offset = deg;
        h.pan = pan;
        return h;
    };
    switch (p) {
    case HarmonyPreset::ThirdAboveSixthBelow: return {v(2, 0.4), v(-5, -0.4)};
    case HarmonyPreset::ThirdAbove: return {v(2, 0.4)};
    case HarmonyPreset::ThirdsAboveBelow: return {v(2, 0.4), v(-2, -0.4)};
    case HarmonyPreset::OctaveDownFifth: return {v(-7, -0.4), v(4, 0.4)};
    case HarmonyPreset::UnisonDouble: return {v(0, 0.4)};
    }
    return {};
}

namespace harmony_detail {

inline bool in(double v, double lo, double hi) { return std::isfinite(v) && v >= lo && v <= hi; }

}  // namespace harmony_detail

inline bool harmony_spec_valid(const HarmonySpec& s, std::string& error) {
    using harmony_detail::in;
    if (s.key.tonic < 0 || s.key.tonic > 11 || !in(s.key.confidence, 0.0, 1.0)) {
        error = "harmony spec: key tonic 0..11 and confidence 0..1";
        return false;
    }
    if (s.voices.empty() || s.voices.size() > kMaxHarmonyVoices) {
        error = "harmony spec: 1 to 4 voices";
        return false;
    }
    for (std::size_t i = 0; i < s.voices.size(); ++i) {
        const HarmonyVoice& v = s.voices[i];
        if (v.degree_offset < -kMaxDegreeOffset || v.degree_offset > kMaxDegreeOffset ||
            !in(v.level_db, -40.0, 0.0) || !in(v.pan, -1.0, 1.0) || !in(v.formant_st, -2.0, 2.0) ||
            !in(v.low_cut_hz, 20.0, 1000.0) || !in(v.humanise.timing_ms, 0.0, 30.0) ||
            !in(v.humanise.cents, 0.0, 25.0) || !in(v.humanise.vibrato_scale, 0.0, 1.5)) {
            error = "harmony spec: voice " + std::to_string(i + 1) + " has a value out of range";
            return false;
        }
    }
    return true;
}

// Render is refused on a low-confidence key the operator did not confirm:
// a wrong key makes wrong notes (ADR-0313 §3).
inline bool harmony_render_allowed(const HarmonySpec& s, std::string& error) {
    if (!harmony_spec_valid(s, error)) return false;
    if (s.key.confidence < kKeyConfirmBelow && !s.key_confirmed) {
        error = "harmony: key confidence below 0.5; confirm the key first";
        return false;
    }
    return true;
}

// ---- note segmentation (pYIN in PR-B) -----------------------------------

// One segment of the lead, in frames of the vocal file. A voiced note has a
// median pitch as fractional MIDI; an unvoiced segment (consonant, breath)
// has none and is followed in unison at -6 dB by every voice.
struct VocalNote {
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    bool voiced = true;
    double midi = 60.0;  // voiced only
};

struct NoteSegmentation {
    double sample_rate = 48000.0;
    std::vector<VocalNote> notes;  // sorted, non-overlapping
    // The pitch track the notes come from, optional: fractional MIDI a frame,
    // 0 where unvoiced, frame i centred on sample i * contour_hop. The
    // renderer separates a note's vibrato from it. Empty (a hand-made
    // segmentation, a fake) means vibrato_scale cannot be applied.
    std::uint64_t contour_hop = 0;
    std::vector<float> contour_midi;
};

inline bool segmentation_valid(const NoteSegmentation& s, std::string& error) {
    if (!(s.sample_rate > 0.0) || !std::isfinite(s.sample_rate)) {
        error = "note segmentation: no sample rate";
        return false;
    }
    std::uint64_t last_end = 0;
    for (std::size_t i = 0; i < s.notes.size(); ++i) {
        const VocalNote& n = s.notes[i];
        if (n.start >= n.end || n.start < last_end || (n.voiced && !harmony_detail::in(n.midi, 0.0, 127.0))) {
            error = "note segmentation: segment " + std::to_string(i + 1) + " is empty, overlaps or has no pitch";
            return false;
        }
        last_end = n.end;
    }
    return true;
}

// ---- JSON ---------------------------------------------------------------

inline json::Value key_estimate_json(const KeyEstimate& k) {
    json::Value o = json::Value::object();
    o.set("tonic", json::Value::integer(k.tonic));
    o.set("mode", json::Value::string(scale_mode_name(k.mode)));
    o.set("confidence", tonematch_json::num(k.confidence));
    return o;
}

inline bool parse_key_estimate(const json::Value& o, KeyEstimate& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "key estimate";
    std::int64_t tonic = 0;
    std::string mode;
    KeyEstimate k;
    if (!tj::keys_ok(o, {"tonic", "mode", "confidence"}, {"tonic", "mode", "confidence"}, doc, error) ||
        !tj::read_int(o, "tonic", tonic, doc, error) || !tj::read_string(o, "mode", mode, doc, error) ||
        !tj::read_double(o, "confidence", k.confidence, doc, error))
        return false;
    if (tonic < 0 || tonic > 11 || !parse_scale_mode(mode, k.mode) || k.confidence < 0.0 || k.confidence > 1.0) {
        error = "key estimate: tonic 0..11, mode major|minor, confidence 0..1";
        return false;
    }
    k.tonic = static_cast<int>(tonic);
    out = k;
    return true;
}

inline json::Value harmony_spec_json(const HarmonySpec& s) {
    using json::Value;
    using tonematch_json::num;
    Value voices = Value::array();
    for (const auto& v : s.voices) {
        Value h = Value::object();
        h.set("timing_ms", num(v.humanise.timing_ms));
        h.set("cents", num(v.humanise.cents));
        h.set("vibrato_scale", num(v.humanise.vibrato_scale));
        Value o = Value::object();
        o.set("degree_offset", Value::integer(v.degree_offset));
        o.set("level_db", num(v.level_db));
        o.set("pan", num(v.pan));
        o.set("humanise", std::move(h));
        o.set("formant_st", num(v.formant_st));
        o.set("low_cut_hz", num(v.low_cut_hz));
        voices.push(std::move(o));
    }
    Value root = Value::object();
    root.set("schema", Value::integer(kHarmonySpecSchema));
    root.set("key", key_estimate_json(s.key));
    root.set("key_confirmed", Value::boolean(s.key_confirmed));
    root.set("seed", Value::integer(s.seed));
    root.set("voices", std::move(voices));
    return root;
}

namespace harmony_detail {

inline bool read_voice(const json::Value& o, HarmonyVoice& v, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "harmony spec";
    static const auto keys = {"degree_offset", "level_db", "pan", "humanise", "formant_st", "low_cut_hz"};
    std::int64_t deg = 0;
    if (!tj::keys_ok(o, keys, keys, doc, error) || !tj::read_int(o, "degree_offset", deg, doc, error) ||
        !tj::read_double(o, "level_db", v.level_db, doc, error) || !tj::read_double(o, "pan", v.pan, doc, error) ||
        !tj::read_double(o, "formant_st", v.formant_st, doc, error) ||
        !tj::read_double(o, "low_cut_hz", v.low_cut_hz, doc, error))
        return false;
    if (deg < -kMaxDegreeOffset || deg > kMaxDegreeOffset) {
        error = "harmony spec: degree_offset out of range";
        return false;
    }
    v.degree_offset = static_cast<int>(deg);
    const json::Value& h = *o.find("humanise");
    return tj::keys_ok(h, {"timing_ms", "cents", "vibrato_scale"}, {"timing_ms", "cents", "vibrato_scale"}, doc,
                       error) &&
           tj::read_double(h, "timing_ms", v.humanise.timing_ms, doc, error) &&
           tj::read_double(h, "cents", v.humanise.cents, doc, error) &&
           tj::read_double(h, "vibrato_scale", v.humanise.vibrato_scale, doc, error);
}

}  // namespace harmony_detail

// Strict and valid (harmony_spec_valid). The confirmation rule is the
// renderer's to apply (harmony_render_allowed), not the parser's.
inline bool parse_harmony_spec(const json::Value& root, HarmonySpec& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "harmony spec";
    static const auto keys = {"schema", "key", "key_confirmed", "seed", "voices"};
    std::int64_t schema = 0, seed = 0;
    HarmonySpec s;
    if (!tj::keys_ok(root, keys, keys, doc, error) || !tj::read_int(root, "schema", schema, doc, error) ||
        !tj::read_int(root, "seed", seed, doc, error) ||
        !tj::read_bool(root, "key_confirmed", s.key_confirmed, doc, error))
        return false;
    if (schema != kHarmonySpecSchema || seed < 0 || seed > 0xffffffffLL) {
        error = "harmony spec: unsupported schema or seed out of range";
        return false;
    }
    s.seed = static_cast<std::uint32_t>(seed);
    if (!parse_key_estimate(*root.find("key"), s.key, error)) return false;
    const json::Value* voices = root.find("voices");
    if (!voices->is_array()) {
        error = "harmony spec: 'voices' is not an array";
        return false;
    }
    for (const auto& o : voices->items()) {
        HarmonyVoice v;
        if (!harmony_detail::read_voice(o, v, error)) return false;
        s.voices.push_back(v);
    }
    if (!harmony_spec_valid(s, error)) return false;
    out = std::move(s);
    return true;
}

inline bool parse_harmony_spec_text(std::string_view text, HarmonySpec& out, std::string& error) {
    json::Value root;
    return tonematch_json::parse_root(text, root, "harmony spec", error) && parse_harmony_spec(root, out, error);
}

}  // namespace sonora::analyze

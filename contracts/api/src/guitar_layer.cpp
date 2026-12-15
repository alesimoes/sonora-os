// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's range checks and pitch helpers (ADR-0381).
#include "sonora/api/guitar_layer.h"

#include <cmath>

namespace sonora::api {

namespace {

constexpr const char kAudioDir[] = "Audio Files/";

bool refuse(std::string& why, const std::string& what) {
    why = what;
    return false;
}

bool in(double v, double lo, double hi) { return std::isfinite(v) && v >= lo && v <= hi; }

bool plain_text(const std::string& s, bool may_be_empty) {
    if (s.size() > kMaxLayerText || (!may_be_empty && s.empty())) return false;
    for (const char c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return false;
    return true;
}

bool ends_with(const std::string& s, const char* tail) {
    const std::string t(tail);
    return s.size() > t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

bool session_audio_path(const std::string& s, const char* tail) {
    if (!plain_text(s, false) || s.rfind(kAudioDir, 0) != 0 || !ends_with(s, tail)) return false;
    if (s.find("..") != std::string::npos || s.find('\\') != std::string::npos) return false;
    return s.size() > sizeof kAudioDir - 1 + std::string(tail).size();
}

bool check_voice(const LayerVoice& v, std::string& why) {
    if (v.semitone < kMinLayerSemitone || v.semitone > kMaxLayerSemitone)
        return refuse(why, "note voice semitone outside C2..C7");
    if (!(std::isfinite(v.hz) && v.hz > 0.0)) return refuse(why, "note voice hz is not a frequency");
    const double exact = 12.0 * std::log2(v.hz / 440.0);
    if (std::fabs(exact - v.semitone) > 0.5 + 1e-9) return refuse(why, "note voice hz is not its semitone");
    return true;
}

bool check_note(const LayerNote& n, std::int64_t length, std::string& why) {
    if (n.start < 0 || n.end <= n.start || n.end > length) return refuse(why, "note span outside the audio");
    if (n.voices.empty() || n.voices.size() > kMaxLayerVoices) return refuse(why, "note needs 1 to 4 voices");
    for (std::size_t i = 0; i < n.voices.size(); ++i) {
        if (!check_voice(n.voices[i], why)) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (n.voices[j].semitone == n.voices[i].semitone) return refuse(why, "note repeats a voice");
    }
    if (!in(n.confidence, 0.0, 1.0)) return refuse(why, "note confidence outside 0..1");
    return true;
}

bool check_settings(const LayerSettings& s, std::string& why) {
    if (!in(s.level_db, kMinLayerLevelDb, kMaxLayerLevelDb)) return refuse(why, "settings level_db outside -40..0");
    if (!in(s.low_cut_hz, kMinLayerLowCutHz, kMaxLayerLowCutHz))
        return refuse(why, "settings low_cut_hz outside 20..1000");
    if (!in(s.presence_db, -kMaxLayerShelfDb, kMaxLayerShelfDb) || !in(s.air_db, -kMaxLayerShelfDb, kMaxLayerShelfDb))
        return refuse(why, "settings presence_db or air_db outside -12..12");
    if (!in(s.pluck, 0.0, 1.0) || !in(s.decay, 0.0, 1.0)) return refuse(why, "settings pluck or decay outside 0..1");
    if (!plain_text(s.reference, true)) return refuse(why, "settings reference is not plain text");
    if (!in(s.fizz_tolerance_db, kMinLayerFizzToleranceDb, kMaxLayerFizzToleranceDb))
        return refuse(why, "settings fizz_tolerance_db outside 0.25..6");
    if (!in(s.confidence_threshold, 0.0, 1.0)) return refuse(why, "settings confidence_threshold outside 0..1");
    return true;
}

bool check_render(const LayerRender& r, std::string& why) {
    if (!r.rendered()) {
        if (!r.track_name.empty() || !r.sidecar.empty()) return refuse(why, "render names a track without a file");
        return true;
    }
    if (!plain_text(r.track_name, false)) return refuse(why, "render track_name is empty or not plain text");
    if (!session_audio_path(r.audio_file, ".wav") || !session_audio_path(r.sidecar, ".guitarlayer.json"))
        return refuse(why, "render paths must be under Audio Files/ with their suffix");
    return true;
}

}  // namespace

const char* layer_articulation_name(LayerArticulation a) {
    return a == LayerArticulation::PalmMute ? "palm_mute" : "open";
}

int layer_semitone_of(double hz) { return static_cast<int>(std::lround(12.0 * std::log2(hz / 440.0))); }

double layer_semitone_hz(int semitone) { return 440.0 * std::exp2(semitone / 12.0); }

bool validate_layer_analysis(const LayerAnalysis& a, std::string& why) {
    if (!plain_text(a.source_name, false)) return refuse(why, "source_name is empty or not plain text");
    if (!in(a.sample_rate, 8000.0, 384000.0)) return refuse(why, "sample_rate outside 8000..384000");
    if (a.length < 0) return refuse(why, "length is negative");
    if (a.analysis_version != kGuitarLayerAnalysisVersion) return refuse(why, "analysis_version is not 1");
    if (a.notes.size() > kMaxLayerNotes) return refuse(why, "more than 20000 notes");
    for (std::size_t i = 0; i < a.notes.size(); ++i) {
        if (!check_note(a.notes[i], a.length, why)) return false;
        if (i > 0 && a.notes[i].start < a.notes[i - 1].start) return refuse(why, "notes are not in start order");
    }
    if (a.messages.size() > kMaxLayerMessages) return refuse(why, "more than 16 messages");
    for (const std::string& m : a.messages)
        if (!plain_text(m, false)) return refuse(why, "a message is empty or not plain text");
    return check_settings(a.settings, why) && check_render(a.render, why);
}

void apply_layer_threshold(LayerAnalysis& a) {
    for (LayerNote& n : a.notes)
        if (!n.user_edited) n.muted = n.confidence < a.settings.confidence_threshold;
}

bool shift_layer_note(LayerNote& n, int semitones) {
    for (const LayerVoice& v : n.voices) {
        const int to = v.semitone + semitones;
        if (to < kMinLayerSemitone || to > kMaxLayerSemitone) return false;
    }
    for (LayerVoice& v : n.voices) {
        v.semitone += semitones;
        v.hz = layer_semitone_hz(v.semitone);
    }
    n.user_edited = true;
    return true;
}

std::size_t layer_sounding_count(const LayerAnalysis& a) {
    std::size_t c = 0;
    for (const LayerNote& n : a.notes) c += n.muted ? 0 : 1;
    return c;
}

std::string layer_file_stem(const std::string& source_name) {
    std::string s = source_name;
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|')
            c = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    if (s.size() > 80) s.resize(80);
    return (s.empty() ? std::string("Guitar") : s) + " Layer";
}

}  // namespace sonora::api

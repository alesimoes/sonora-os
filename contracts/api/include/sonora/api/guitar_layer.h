// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer (ADR-0381): the notes `sonora-analyze guitar-layer analyze`
// detects on a distorted guitar, the user's review of them and the settings
// of the clean plucked-string layer `guitar-layer render` synthesizes from
// them. One plain-data document, schema "sonora.guitar_layer/1": the analyser
// writes it, the window edits it, the render reads it and writes it again as
// the sidecar next to the rendered file. It is not an engine command and
// carries no protocol bump: the render is placed by "mix.plan.apply"
// (ADR-0307, the AddSource/PlaceRegion pair), one Compound, one undo step.
//
// No MIDI: a pitch is Hz plus a semitone index counted from A4 = 440 Hz
// (0 is A4, -29 is the low E string), never a MIDI note number.
//
// The decoder checks shape, caps and ranges; it never clamps. A value out of
// range is the writer's bug and is refused with a reason.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::api {

inline constexpr const char* kGuitarLayerSchema = "sonora.guitar_layer/1";
inline constexpr unsigned kGuitarLayerAnalysisVersion = 1;

inline constexpr std::size_t kMaxLayerVoices = 4;
// A three-minute song of sixteenths at 200 BPM is about 2400 notes.
inline constexpr std::size_t kMaxLayerNotes = 20000;
inline constexpr std::size_t kMaxLayerText = 256;
inline constexpr std::size_t kMaxLayerMessages = 16;

// C2 (65.4 Hz, a drop tuning's low string) to C7 (2093 Hz), as semitones from A4.
inline constexpr int kMinLayerSemitone = -33;
inline constexpr int kMaxLayerSemitone = 27;

// A voice beyond the second of a chord (power chords are root + fifth, plus
// the octave) is shown at most at this confidence, so it is muted by default.
inline constexpr double kLayerPolyConfidenceCap = 0.5;

inline constexpr double kMinLayerLevelDb = -40.0, kMaxLayerLevelDb = 0.0;
inline constexpr double kDefaultLayerLevelDb = -12.0;
inline constexpr double kMinLayerLowCutHz = 20.0, kMaxLayerLowCutHz = 1000.0;
inline constexpr double kDefaultLayerLowCutHz = 250.0;
inline constexpr double kMaxLayerShelfDb = 12.0;   // presence and air, +/-
inline constexpr double kMinLayerFizzToleranceDb = 0.25, kMaxLayerFizzToleranceDb = 6.0;
inline constexpr double kDefaultLayerFizzToleranceDb = 1.0;   // ADR-0379's value
inline constexpr double kDefaultLayerConfidenceThreshold = 0.6;
// The fizz band the layer may never raise past the target + tolerance.
inline constexpr double kLayerFizzLowHz = 5000.0, kLayerFizzHighHz = 9000.0;

enum class LayerArticulation : unsigned { Open, PalmMute };
const char* layer_articulation_name(LayerArticulation a);   // "open", "palm_mute"

// semitone == round(12 * log2(hz / 440)); a detected pitch may sit up to half
// a semitone off its index, a user-shifted one sits on it.
struct LayerVoice {
    double hz = 440.0;
    int semitone = 0;

    bool operator==(const LayerVoice& o) const { return hz == o.hz && semitone == o.semitone; }
};

// [start, end) in frames at LayerAnalysis::sample_rate, from the start of the
// analysed audio. voices[0] is the root; 1..kMaxLayerVoices, no repeat.
// muted: left out of the render (a low-confidence note is muted by the
// analyser; the user may unmute it). user_edited: the threshold no longer
// decides its muted flag.
struct LayerNote {
    std::int64_t start = 0;
    std::int64_t end = 0;
    std::vector<LayerVoice> voices;
    LayerArticulation articulation = LayerArticulation::Open;
    double confidence = 1.0;   // 0..1
    bool muted = false;
    bool user_edited = false;

    bool operator==(const LayerNote& o) const {
        return start == o.start && end == o.end && voices == o.voices && articulation == o.articulation &&
               confidence == o.confidence && muted == o.muted && user_edited == o.user_edited;
    }
};

// How the layer is shaped (ADR-0381 §4). presence_db (2-5 kHz) and air_db
// (above 5 kHz) are offsets on the target the reference sets (no reference:
// the built-in target, presence +2 dB and air +1 dB over the guitar). pluck:
// 0 dark, picked at the middle of the string; 1 bright, at the bridge.
// decay: 0 short, 1 long ring. reference: a file the user picked, as given;
// empty: none.
struct LayerSettings {
    double level_db = kDefaultLayerLevelDb;
    double low_cut_hz = kDefaultLayerLowCutHz;
    double presence_db = 0.0;
    double air_db = 0.0;
    double pluck = 0.5;
    double decay = 0.5;
    std::string reference;
    double fizz_tolerance_db = kDefaultLayerFizzToleranceDb;
    double confidence_threshold = kDefaultLayerConfidenceThreshold;

    bool operator==(const LayerSettings& o) const {
        return level_db == o.level_db && low_cut_hz == o.low_cut_hz && presence_db == o.presence_db &&
               air_db == o.air_db && pluck == o.pluck && decay == o.decay && reference == o.reference &&
               fizz_tolerance_db == o.fizz_tolerance_db && confidence_threshold == o.confidence_threshold;
    }
};

// The render under the session folder; all empty before one. Paths are
// relative, under "Audio Files/", no "..": audio_file ends ".wav", sidecar
// ".guitarlayer.json".
struct LayerRender {
    std::string track_name;   // "<source> Layer"; 1..kMaxLayerText when rendered
    std::string audio_file;
    std::string sidecar;

    bool rendered() const { return !audio_file.empty(); }
    bool operator==(const LayerRender& o) const {
        return track_name == o.track_name && audio_file == o.audio_file && sidecar == o.sidecar;
    }
};

struct LayerAnalysis {
    std::string source_name;            // the guitar strip's name, 1..kMaxLayerText
    std::uint64_t source_strip = 0;     // its id in the session; 0: unknown
    double sample_rate = 48000.0;       // 8000..384000
    std::int64_t length = 0;            // analysed frames, >= every note's end
    unsigned analysis_version = kGuitarLayerAnalysisVersion;
    std::vector<LayerNote> notes;       // by start, at most kMaxLayerNotes
    LayerSettings settings;
    LayerRender render;
    // "3 chords of 3+ voices muted: low confidence". Display only.
    std::vector<std::string> messages;

    bool operator==(const LayerAnalysis& o) const {
        return source_name == o.source_name && source_strip == o.source_strip && sample_rate == o.sample_rate &&
               length == o.length && analysis_version == o.analysis_version && notes == o.notes &&
               settings == o.settings && render == o.render && messages == o.messages;
    }
};

// {"schema":"sonora.guitar_layer/1","source_name":..,"source_strip":..,
//  "sample_rate":..,"length":..,"analysis_version":1,
//  "notes":[{"start":..,"end":..,"voices":[{"hz":..,"semitone":..}],
//            "articulation":"open","confidence":..,"muted":false,"user_edited":false}],
//  "settings":{"level_db":..,"low_cut_hz":..,"presence_db":..,"air_db":..,"pluck":..,
//              "decay":..,"reference":"","fizz_tolerance_db":..,"confidence_threshold":..},
//  "render":{"track_name":"","audio_file":"","sidecar":""},"messages":[..]}
// Numbers as "%.17g" in the C locale, so a decode gives back the same doubles.
std::string encode_layer_analysis(const LayerAnalysis& a);
// False, with `why`, for text that is not this schema: a missing, repeated
// or unknown key, a wrong type, a non-finite number, more than a cap, or a
// value outside its range.
bool decode_layer_analysis(const std::string& json, LayerAnalysis& out, std::string& why);
bool validate_layer_analysis(const LayerAnalysis& a, std::string& why);

int layer_semitone_of(double hz);
double layer_semitone_hz(int semitone);

// Every note the user did not edit takes muted = confidence < threshold.
// Never invents, removes or moves a note.
void apply_layer_threshold(LayerAnalysis& a);
// Moves every voice by `semitones` onto exact equal-tempered pitches and marks
// the note user-edited; false, unchanged, when a voice would leave the range.
bool shift_layer_note(LayerNote& n, int semitones);
// Notes the render plays.
std::size_t layer_sounding_count(const LayerAnalysis& a);

// The one file stem a render and a reopen agree on: "<source> Layer", the
// characters a file name cannot hold as '_'. A re-render appends " N" (N >= 2).
std::string layer_file_stem(const std::string& source_name);
inline constexpr const char* kLayerSidecarSuffix = ".guitarlayer.json";

}  // namespace sonora::api

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Voice asset of Tone Match Drum (ADR-0325 §2). RESERVED: the types and
// their JSON are the contract; the Voice stage itself (fit, trigger, player)
// is slice D4 and waits on the owner's veto window (ADR-0327 §3). Nothing
// here plays audio.
//
// A Voice is a one-shot *synthesised* from fitted parameters (modes, noise
// band, transient), never cut from a record (ADR-0011 §3.3, ADR-0326 §4).
// Two content-addressed files in the session, beside the Timbre `.nam`:
//
//   <session>/assets/tonematch/<sha256>.voice.json   the synth parameters
//   <session>/assets/tonematch/<sha256>.wav          its render, 48 kHz mono
//                                                    float, <= 1 s
//
// The RT player only reads the buffer; the parameters are the provenance
// and let a later version re-render bit-identically.
//
//   {"schema": 1, "class": "kick", "sample_rate": 48000, "length_s": 0.6,
//    "modes": [{"freq_hz": 52.0, "amp": 1.0, "decay_ms": 180.0}, ...],
//    "noise": {"low_hz": 2000.0, "high_hz": 9000.0, "level_db": -18.0,
//              "decay_ms": 40.0},
//    "transient": {"level_db": -6.0, "length_ms": 3.0},
//    "wav_sha256": "..."}
//
// Control-thread code: allocates, never on an audio thread, never throws.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/tonematch_drum/drum_class.h"

namespace sonora::tonematch_drum {

constexpr int kVoiceSchema = 1;
constexpr int kVoiceSampleRate = 48000;
constexpr float kVoiceMaxLengthS = 1.0f;
constexpr std::size_t kVoiceMaxModes = 32;

struct VoiceMode {
    float freq_hz = 0.0f;   // (20, sample_rate / 2)
    float amp = 0.0f;       // [0, 1]
    float decay_ms = 0.0f;  // (0, 2000]
};

struct VoiceNoise {
    float low_hz = 0.0f;
    float high_hz = 0.0f;   // low_hz < high_hz < sample_rate / 2
    float level_db = -96.0f;
    float decay_ms = 1.0f;
};

struct VoiceTransient {
    float level_db = -96.0f;
    float length_ms = 0.0f;  // [0, 20]
};

struct VoiceParams {
    DrumClass cls = DrumClass::Kick;
    int sample_rate = kVoiceSampleRate;
    float length_s = 0.5f;
    std::vector<VoiceMode> modes;  // 1..kVoiceMaxModes
    VoiceNoise noise;
    VoiceTransient transient;
    std::string wav_sha256;  // the render's bytes
};

// Refusals, never throws: ranges above, a sample rate other than 48 kHz, no
// mode or too many, a wav hash that is not a sha256.
std::vector<std::string> validate_voice(const VoiceParams& v);
// Strict: unknown keys and a newer schema are refused.
std::vector<std::string> parse_voice(std::string_view json_text, VoiceParams& out);
std::string format_voice(const VoiceParams& v);
bool operator==(const VoiceParams& a, const VoiceParams& b);

// "assets/tonematch/<sha>.voice.json" and "<sha>.wav"; empty when `sha` is
// not a sha256.
std::string voice_json_relative_path(std::string_view sha);
std::string voice_wav_relative_path(std::string_view sha);

// The plugin state's reference to a Voice (both files by content address).
struct VoiceAsset {
    std::string sha256;         // of the .voice.json bytes
    std::string relative_path;  // voice_json_relative_path(sha256)
    std::string wav_sha256;     // of the .wav bytes
    std::string wav_relative_path;
};

// Paths must be the content addresses, so a hostile state cannot point
// outside assets/tonematch; the two files must differ.
std::vector<std::string> validate_voice_asset(const VoiceAsset& a);
bool operator==(const VoiceAsset& a, const VoiceAsset& b);

}  // namespace sonora::tonematch_drum

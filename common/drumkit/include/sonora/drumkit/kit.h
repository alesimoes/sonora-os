// SPDX-License-Identifier: GPL-3.0-or-later
//
// A drum kit (ADR-0400): kick, snare and tom hits the user cut out of a file, or
// kept as WAV hits, for AS Drum Trigger to play over a recorded drum.
//
// One chosen hit is a whole piece: a kit with a single sample per drum is the
// normal case, and layers and round robins are what a richer source allows.
//
// User data under ADR-0400 section 2: a kit is never committed, packaged,
// uploaded or put in a report. Not for the audio thread: it owns vectors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::drumkit {

// Append-only: the plugin's `drum` parameter and saved sessions use the values.
enum class Drum : std::uint8_t { Kick, Snare, HighTom, MidTom, FloorTom };
constexpr std::size_t kDrumCount = 5;
inline constexpr Drum kAllDrums[kDrumCount] = {Drum::Kick, Drum::Snare, Drum::HighTom, Drum::MidTom, Drum::FloorTom};
// The words files, commands and the interface's keys use, by Drum.
inline constexpr const char* kDrumWords[kDrumCount] = {"kick", "snare", "high_tom", "mid_tom", "floor_tom"};

constexpr std::size_t drum_index(Drum d) { return static_cast<std::size_t>(d); }
constexpr bool is_tom(Drum d) { return d == Drum::HighTom || d == Drum::MidTom || d == Drum::FloorTom; }
inline const char* drum_word(Drum d) { return drum_index(d) < kDrumCount ? kDrumWords[drum_index(d)] : ""; }
// For a sentence: "floor tom".
const char* drum_name(Drum d);
// False, and `out` untouched, for a word that is no drum.
bool drum_from_word(const std::string& word, Drum& out);

constexpr std::uint32_t kKitRate = 48000;
constexpr std::uint32_t kMaxChannels = 2;
constexpr std::size_t kMaxSamples = 64;
constexpr std::uint32_t kMaxLayers = 4;
constexpr std::uint32_t kMaxRoundRobins = 8;
constexpr std::size_t kMaxSampleFrames = kKitRate;  // 1 s
constexpr std::size_t kMaxNameBytes = 80;
constexpr std::size_t kMaxNoteBytes = 500;
// The most a sample may hold before its anchor. The trigger starts a sample
// this early to land its anchor on the hit's, so its look-ahead has to cover
// it: a longer lead would arrive late however the plugin tried
// (native/drumtrigger.h, "Timing").
constexpr double kMaxLeadMs = 4.0;
constexpr float kMaxLeadFrames = 192.0f;  // kMaxLeadMs at kKitRate

struct Sample {
    Drum drum = Drum::Kick;
    std::uint32_t layer = 0;        // 0 is the softest
    std::uint32_t round_robin = 0;  // alternatives of one layer
    // The point that lands on the played hit, in frames from the sample's
    // start, as dsp/drum_anchor.h defines it. A fraction is meaningful.
    float anchor_frame = 0.0f;
    float gain_db = 0.0f;   // applied when played
    float level_db = 0.0f;  // the sample's own peak, dBFS: orders the layers
    // True: the aligned average of `hits_averaged` hits. False: one hit,
    // exactly as it was cut or imported.
    bool composite = false;
    std::uint32_t hits_averaged = 1;
    std::vector<float> audio;  // interleaved, DrumKit::channels, at kKitRate

    std::size_t frames(std::uint32_t channels) const { return channels == 0 ? 0 : audio.size() / channels; }
};

struct DrumKit {
    std::string name;
    std::string source_note;  // where the hits came from, in the user's words
    std::uint32_t channels = 1;
    std::vector<Sample> samples;
};

// What a list shows of one drum.
struct PieceInfo {
    std::uint32_t layers = 0;  // 0: the kit does not have this drum
    std::uint32_t samples = 0;
    bool composite = false;  // any sample is an average
};

struct KitInfo {
    std::string name;
    std::string source_note;
    std::uint32_t channels = 1;
    PieceInfo kick, snare, high_tom, mid_tom, floor_tom;

    const PieceInfo& piece(Drum drum) const;
    PieceInfo& piece(Drum drum) { return const_cast<PieceInfo&>(static_cast<const KitInfo&>(*this).piece(drum)); }
};

KitInfo kit_info(const DrumKit& kit);

// Every rule of the contract: the caps, finite audio, no two samples in one
// place, layers and round robins counted from 0 without a gap, the anchor
// inside the sample and its lead. `error` is a sentence for the user.
bool check_kit(const DrumKit& kit, std::string& error);

}  // namespace sonora::drumkit

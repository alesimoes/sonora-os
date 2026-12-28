// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Cab's cabinets, speakers, microphones and microphone places (ADR-0417
// section 5), in the order of its "cabinet", "speaker", "mic" and "position"
// choices. The processor and the editor both read this table; the acoustics
// are the processor's own (plugins/native/cab/src/cab_model.h).
//
// The names are ours. The figures are what the maker of that class of speaker
// or microphone states (the two notes of 2026-12-27 in brain/research). 0, or
// Magnet::Unknown, is "no source": the editor leaves the line out, it never
// prints a guess.
//
// Append only: a choice's number is in saved sessions.
#pragma once

#include <cstdint>

namespace sonora::cabinets {

enum class Magnet : std::uint8_t { Unknown, Ceramic, Alnico };
enum class Back : std::uint8_t { Open, Closed };

struct SpeakerInfo {
    const char* name;       // the choice's text
    double inches, watts;
    Magnet magnet;
    double ohms;
    double resonance_hz;    // Fs, free air
    double low_hz, high_hz; // the stated range
    double sensitivity_db;  // 1 W, 1 m
};
// Choice 0, Matched, is the speaker of the cabinet's own row and no entry here.
inline constexpr SpeakerInfo kSpeakers[] = {
    {"broad 75", 12, 75, Magnet::Ceramic, 16, 85, 80, 5000, 97},
    {"warm 25", 12, 25, Magnet::Ceramic, 16, 75, 75, 5000, 98},
    {"forward 60", 12, 60, Magnet::Ceramic, 16, 75, 70, 5000, 100},
    {"tight 20", 12, 20, Magnet::Ceramic, 15, 75, 75, 5000, 96},
    {"bell 15", 12, 15, Magnet::Alnico, 15, 75, 75, 5000, 100},
    {"solid 100", 12, 100, Magnet::Ceramic, 8, 85, 80, 5500, 99},
};
inline constexpr std::uint32_t kSpeakerCount = sizeof kSpeakers / sizeof kSpeakers[0];

// One speaker on the front, in fractions: the centre of the front's width and
// height from its top left, the cone's radius of its width.
struct SpeakerPlace {
    double x, y, radius;
};
constexpr std::uint32_t kMaxSpeakers = 8;

struct CabinetInfo {
    std::uint32_t choice;  // "cabinet"
    const char* name;      // the choice's text
    Back back;
    bool slanted;          // the upper half leans back
    double width, height;  // the front's proportions, any unit; not printed
    std::uint32_t speaker_count;
    SpeakerPlace place[kMaxSpeakers];
    // The "speaker" choice Matched stands for. 0: an older cabinet, a voicing
    // with no speaker of its own to name, which "speaker" and "distance" do
    // not move.
    std::uint32_t matched;
};

// Choice 0, Own, is a loaded or built-in response and has no entry.
inline constexpr CabinetInfo kCabinets[] = {
    {1, "1x12 open", Back::Open, false, 500, 440, 1, {{0.5, 0.5, 0.27}}, 0},
    {2, "2x12 open", Back::Open, false, 670, 500, 2, {{0.27, 0.5, 0.20}, {0.73, 0.5, 0.20}}, 0},
    {3, "4x10 open", Back::Open, false, 600, 580, 4,
     {{0.27, 0.27, 0.19}, {0.73, 0.27, 0.19}, {0.27, 0.73, 0.19}, {0.73, 0.73, 0.19}}, 0},
    {4, "4x12 vintage", Back::Closed, false, 770, 755, 4,
     {{0.27, 0.27, 0.18}, {0.73, 0.27, 0.18}, {0.27, 0.73, 0.18}, {0.73, 0.73, 0.18}}, 0},
    {5, "4x12 modern", Back::Closed, false, 770, 755, 4,
     {{0.27, 0.27, 0.18}, {0.73, 0.27, 0.18}, {0.27, 0.73, 0.18}, {0.73, 0.73, 0.18}}, 0},
    {6, "8x10 bass", Back::Closed, false, 660, 1200, 8,
     {{0.28, 0.14, 0.17}, {0.72, 0.14, 0.17}, {0.28, 0.38, 0.17}, {0.72, 0.38, 0.17},
      {0.28, 0.62, 0.17}, {0.72, 0.62, 0.17}, {0.28, 0.86, 0.17}, {0.72, 0.86, 0.17}}, 0},
    // Shapes, computed from a speaker, a box and a microphone (ADR-0417).
    {7, "4x12 slant", Back::Closed, true, 770, 755, 4,
     {{0.27, 0.27, 0.18}, {0.73, 0.27, 0.18}, {0.27, 0.73, 0.18}, {0.73, 0.73, 0.18}}, 1},
    {8, "4x12 straight", Back::Closed, false, 770, 755, 4,
     {{0.27, 0.27, 0.18}, {0.73, 0.27, 0.18}, {0.27, 0.73, 0.18}, {0.73, 0.73, 0.18}}, 2},
    {9, "4x12 oversize", Back::Closed, false, 835, 765, 4,
     {{0.27, 0.27, 0.165}, {0.73, 0.27, 0.165}, {0.27, 0.73, 0.165}, {0.73, 0.73, 0.165}}, 3},
    // Two speakers: its original has two.
    {10, "2x12 combo", Back::Open, false, 702, 556, 2, {{0.27, 0.52, 0.195}, {0.73, 0.52, 0.195}}, 5},
    {11, "2x12 closed", Back::Closed, false, 780, 520, 2, {{0.27, 0.5, 0.175}, {0.73, 0.5, 0.175}}, 3},
};
inline constexpr std::uint32_t kCabinetCount = sizeof kCabinets / sizeof kCabinets[0];
inline constexpr std::uint32_t kFirstShape = 7;

// Null for Own and for a number that is no cabinet.
constexpr const CabinetInfo* cabinet(std::uint32_t choice) noexcept {
    return choice >= 1 && choice <= kCabinetCount ? &kCabinets[choice - 1] : nullptr;
}
// The speaker a pair of choices plays; null where there is none to name.
constexpr const SpeakerInfo* speaker(std::uint32_t cabinet_choice, std::uint32_t speaker_choice) noexcept {
    const CabinetInfo* c = cabinet(cabinet_choice);
    if (c == nullptr || c->matched == 0) return nullptr;
    const std::uint32_t n = speaker_choice >= 1 && speaker_choice <= kSpeakerCount ? speaker_choice : c->matched;
    return &kSpeakers[n - 1];
}

// The cabinet, speaker choice and microphone a head is offered with, by its
// "voice" choice. The speaker is the class usually met with that head; no
// claim about any record. `sourced` false: our choice.
struct Partner {
    std::uint32_t voice, cabinet, speaker, mic;
    bool sourced;
};
inline constexpr Partner kPartners[] = {
    {5, 7, 1, 0, false},   // razor
    {6, 8, 2, 0, true},    // brass
    {7, 7, 1, 0, true},    // crown head
    {8, 9, 3, 0, true},    // anvil
    {9, 10, 5, 1, true},   // chime
    {10, 8, 3, 0, false},  // bulwark
    {11, 7, 6, 0, false},  // forge
    {12, 11, 3, 0, false}, // ember
    {13, 8, 4, 0, true},   // apex
};

enum class MicKind : std::uint8_t { SmallDynamic, Ribbon, LargeDynamic, Condenser };
struct MicInfo {
    const char* name;  // the choice's text
    MicKind kind;
    double low_hz, high_hz;  // the stated range
};
inline constexpr MicInfo kMics[] = {{"dynamic", MicKind::SmallDynamic, 40, 15000},
                                    {"ribbon", MicKind::Ribbon, 30, 15000},
                                    {"large dynamic", MicKind::LargeDynamic, 30, 17000},
                                    {"condenser", MicKind::Condenser, 20, 18000}};
inline constexpr std::uint32_t kMicCount = sizeof kMics / sizeof kMics[0];

// A place on the cone. `radius`: from the centre, 0, to the edge, 1. The
// choices are in the order they were added, not of radius: a view that lays
// them out, or snaps a drag to them, goes by radius.
struct MicSpot {
    const char* name;  // the choice's text
    double radius;
};
inline constexpr MicSpot kSpots[] = {
    {"cap", 0.0}, {"cap edge", 0.28}, {"cone", 0.65}, {"mid cone", 0.45}, {"surround", 0.92}};
inline constexpr std::uint32_t kSpotCount = sizeof kSpots / sizeof kSpots[0];

constexpr std::uint32_t nearest_spot(double radius) noexcept {
    std::uint32_t best = 0;
    double least = 1e9;
    for (std::uint32_t i = 0; i < kSpotCount; ++i) {
        const double d = radius > kSpots[i].radius ? radius - kSpots[i].radius : kSpots[i].radius - radius;
        if (d < least) {
            least = d;
            best = i;
        }
    }
    return best;
}

// "distance": centimetres from the grille cloth to the microphone. The cone's
// plane is kGrilleCm behind it.
inline constexpr double kMinDistanceCm = 0.0, kDefaultDistanceCm = 2.5, kMaxDistanceCm = 30.0;
inline constexpr double kGrilleCm = 2.0;  // our choice

}  // namespace sonora::cabinets

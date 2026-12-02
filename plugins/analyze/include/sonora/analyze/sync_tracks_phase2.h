// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Phase 2 block of the Sync Tracks report (design 18.8): the drum kit,
// its windowed tempo, the beats, the kit figures, the run-overs and the
// tempo map proposed. Written only when Phase 2 ran ("Align drums"); a
// report with this block is schema 2, one without it stays schema 1 byte
// for byte (validation D16), and the strict reader takes both.
//
// Frames are session frames, integers, as in the rest of the report.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::analyze {

constexpr int kSyncReportSchemaPhase2 = 2;

// Below this a window is reported and not used: no hit inside it moves (18.3).
constexpr double kSyncWindowMinConfidence = 0.5;

// One track the planner proposed for the kit, or the operator ticked.
struct SyncDrumTrack {
    std::uint64_t id = 0;
    std::string role;            // "kick", "snare", "hat", "tom", "overhead", "room", "other"...
    bool in_kit = false;         // proposed (or confirmed) as a member
    std::uint64_t linked_to = 0; // the same-source track it moves with; 0 none
};

// A run of whole bars at one tempo (18.3). Bars count from 1.
struct SyncTempoWindow {
    int from_bar = 1;
    int to_bar = 1;
    std::int64_t from_frame = 0;
    std::int64_t to_frame = 0;
    double bpm = 0.0;
    double confidence = 0.0;  // 0..1
    int hits = 0;
};

// What the kit alignment did (18.5), and its worst join.
struct SyncKitFigures {
    std::string preset;           // "minimal", "natural" or "tight"
    int hits_moved = 0;
    int hits_total = 0;
    double largest_shift_ms = 0.0;
    int skipped_joins = 0;
    double worst_level_db = 0.0;  // the worst join's level change
    double worst_jump = 0.0;      // and its step
    double worst_kink = 0.0;
};

// A kick that lands on the one before it (18.6), or a split unison.
struct SyncRunOver {
    std::int64_t frame = 0;
    int bar = 1;
    int beat = 1;
    std::string kind;          // "runover" or "split_unison"
    bool on_body = false;      // landed on the previous kick's ring
    double interval_ms = 0.0;  // as played
    double grid_ms = 0.0;      // as the grid wants it
    std::string outcome;       // "fixed" or "too_close"
};

struct SyncTempoEntry {
    std::int64_t at = 0;
    double bpm = 0.0;
    std::array<std::uint32_t, 2> meter{{4, 4}};
};

struct SyncPhase2 {
    std::vector<SyncDrumTrack> tracks;
    int backbone_hits = 0;
    int ghost_hits = 0;
    double scatter_ms = 0.0;
    std::vector<SyncTempoWindow> windows;
    // The grid's beat frames; the written map's own when `tempo_written`.
    std::vector<std::int64_t> beats;
    SyncKitFigures kit;
    std::vector<SyncRunOver> runovers;
    // The map proposed, one entry per window plus the lead-in at frame 0.
    std::vector<SyncTempoEntry> tempo_entries;
    // True: the analysis targeted this map's beats (`--write-tempo-map`),
    // so writing it keeps the ruler and the audio on the same frame.
    bool tempo_written = false;
};

}  // namespace sonora::analyze

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, the kit planner's own types (design brain/research/
// sync-tracks-algorithm.md 18.5 to 18.7). The planner reads the drum
// analysis through `KitInput`, a plain view the analysis fills (18.1 to
// 18.3, 18.6's detection), so the planner is tested on its own: a test
// hands it a synthetic grid and hits with known deviations (D9 to D11).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "synctracks/fit.h"
#include "synctracks/joins.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

enum class KitRole { kick, snare };

// 18.5: Minimal is the product default; Natural and Tight straighten the
// feel and are never the kit's default.
enum class KitPreset { minimal, natural, tight };
const char* kit_preset_name(KitPreset p);

// One backbone hit (18.1: kicks and snares merged across mics), against the
// grid position it belongs to (the nearest beat, or sixteenth between beats).
struct KitHit {
    std::size_t onset = 0;   // index into KitInput::onsets (the kit unit's pooled onsets)
    KitRole role = KitRole::kick;
    double at = 0.0;         // frames: the merged hit, the earliest of its mics
    double grid = 0.0;       // frames: its grid position (the written map's when the map is written, 18.4)
    double spacing = 0.0;    // frames: distance to the neighbouring grid positions (the scan clamp, 6.8)
    int window = -1;         // index into KitInput::windows; -1: outside every window
    bool ghost = false;      // A_i < 0.25 A_top: kept as an onset, never moved by the rules
};

// A window of 18.3 as far as the planner needs it.
struct KitWindow {
    double scatter = 0.0;    // s_j, frames
    bool usable = true;      // confidence >= 0.5; a hit in an unusable window is never moved
};

// A run-over found by the analysis (18.6): two consecutive merged kicks, or
// a kick and a snare; indices into KitInput::hits, `first` the earlier.
struct KitRunOver {
    std::size_t first = 0, second = 0;
    std::string kind;        // "rushed" or "on_snare"
    bool on_body = false;    // the severity: it lands on the first kick's ring
    int bar = 0, beat = 0;   // 1-based, for the report's line
};

constexpr std::size_t kNoHit = static_cast<std::size_t>(-1);

// Near-coincident attacks of different drums, moved as one (kit_gesture.h).
struct KitGesture {
    std::size_t first = 0, last = 0;   // its onsets in KitInput::onsets, inclusive
    std::vector<std::size_t> hits;     // into KitInput::hits
    std::size_t anchor = kNoHit;       // the hit whose shift the gesture takes
};

struct KitInput {
    std::vector<Onset> onsets;      // the kit unit's onsets, pooled over every mic (4.5)
    std::vector<KitHit> hits;       // time-ordered
    std::vector<KitWindow> windows;
    std::vector<KitRunOver> runovers;
    // The kit stage's gestures, time-ordered, and which onsets it added to
    // the pool; both empty when the planner is driven on its own.
    std::vector<KitGesture> gestures;
    std::vector<char> hidden;
    // 18.1 and D13: nothing is applied to the kit until the operator has
    // confirmed the list, and every track the analysis links to a kit track
    // (same source) must be in the kit unit.
    bool confirmed = false;
    std::vector<std::uint64_t> members_wanted;
};

struct KitSettings {
    double rate = 48000.0;
    KitPreset preset = KitPreset::minimal;
    double tolerance_ms = 5.0;   // "in time" (owner)
    double scan_ms = 50.0;       // 6.8's half-width, also clamped to 0.45 * spacing
    double far_ms = 15.0;        // Minimal's floor: |e| > max(far_ms, far_sigma * s_j)
    double far_sigma = 2.5;
    double natural_share = 0.8;  // Natural moves 80 % of the way
    double too_close_ms = 6.0;   // 18.6: no join fits between the first's end and the second's attack
    double min_piece_ms = 40.0;  // a piece shorter than this cannot carry a join on each side
    Gate gate;                   // 7.6, applied on every mic
};

// Why a hit has the shift it has; one per hit, for the report and tests.
enum class KitWhy : std::uint8_t {
    kept,          // inside the preset's rule
    far,           // Minimal: beyond max(15 ms, 2.5 s_j)
    runover,       // moved to resolve a run-over
    preset,        // Natural or Tight: beyond the tolerance
    unscanned,     // nothing within the scan of its grid position: neutral
    unusable,      // its window is unusable (confidence < 0.5)
    too_close,     // part of a run-over too close to separate: left
    dropped,       // the plan check (18.5) dropped the move
    no_join        // no join passed the gate on every mic: the move was dropped
};
const char* kit_why_name(KitWhy w);

struct KitRunOverOutcome {
    KitRunOver runover;
    double frame = 0.0;          // the second hit
    double interval_ms = 0.0;    // before
    double grid_ms = 0.0;        // G
    double after_ms = 0.0;       // the interval as planned
    std::string outcome;         // "fixed", "too close", "not moved" (dropped or no join)
};

// The report block's kit figures (18.8: kit and runovers[]).
struct KitFigures {
    std::string preset;
    int hits_total = 0;
    int hits_moved = 0;
    double largest_shift_ms = 0.0;
    double median_shift_ms = 0.0;  // over the moved hits
    int runovers_resolved = 0;
    int runovers_too_close = 0;
    int dropped_by_check = 0;
    int joins = 0;
    int skipped_joins = 0;
    double worst_level_db = 0.0;
    double worst_jump = 0.0;
    double worst_kink = 0.0;
};

struct KitPlan {
    std::vector<std::int64_t> shift;  // per hit, frames (0: not moved)
    std::vector<double> error;        // per hit, e = at - grid, frames
    std::vector<KitWhy> why;
    std::vector<Piece> pieces;        // the kit's pieces on the pooled onsets
    std::vector<JoinPlan> joins;      // pieces.size() - 1
    std::vector<KitRunOverOutcome> runovers;
    KitFigures figures;
};

}  // namespace sonora::analyze::synctracks

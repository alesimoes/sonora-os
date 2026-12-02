// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2 (design sync-tracks-algorithm.md section 18): the
// shared contract between the drum analysis (P2-A, phase2/drum_*.cpp), the
// kit planner (P2-B, phase2/kit_plan.*) and the window (P2-C). Every time
// is in session frames (double, the same clock as Onset::peak) unless the
// name ends in _s or _ms. Beat index k counts from bar 1's downbeat (k = 0);
// bar b (1-based) starts at k = (b - 1) * beats_per_bar.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct SyncSettings;

namespace phase2 {

enum class DrumRole { none, kick, snare, tom, hat, overhead };

// "none", "kick", "snare", "tom", "hat", "overhead": the report's strings.
const char* drum_role_name(DrumRole r);

// One track as the analysis sees it: its own mono render (members summed)
// and its name, which only breaks ties (18.1).
struct DrumTrackInput {
    std::uint64_t id = 0;
    std::string name;
    std::vector<float> audio;
};

// Phase 2's own settings, beside the v1 SyncSettings.
struct Phase2Settings {
    double rate = 48000.0;
    int beats_per_bar = 4;
    // The operator's kit list (--kit). Empty: the analysis proposes one and
    // DrumAnalysis::kit_confirmed is false; nothing may be applied to the kit.
    std::vector<std::uint64_t> kit_ids;
    int bar1_shift = 0;          // whole beats, + later, - earlier (--bar1-shift)
    bool link_same_source = true;  // false: D13's "linking forced off"
    double session_bpm = 0.0;      // > 0: a prior for the pulse only
    // Each track's own name by id (the session's), the role test's tie-break.
    // It wins over DrumTrackInput::name, which a caller may only know as the
    // group's name.
    std::vector<std::pair<std::uint64_t, std::string>> track_names;
    // The session's group names by member id (one pair per membership).
    // With the track's own name they decide the proposed kit (kit_names.h).
    std::vector<std::pair<std::uint64_t, std::string>> track_groups;
};

// One track's verdict (report drums.tracks[]).
struct TrackRole {
    std::uint64_t id = 0;
    std::string name;
    DrumRole role = DrumRole::none;
    double role_confidence = 0.0;  // 0..1, timbre only
    bool from_name = false;        // the name broke a tie
    bool proposed = false;         // in the analysis' proposed kit
    bool in_kit = false;           // in the kit used (the operator's list when given)
    std::uint64_t linked_to = 0;   // same source as this kit track (0: none)
    std::size_t onsets = 0;
};

// One merged backbone (or secondary) hit (18.1).
struct DrumHit {
    double t = 0.0;              // the earliest member's peak, frames
    double start = 0.0, end = 0.0;  // its attack geometry on the close mic (4.3)
    double amp = 0.0;            // A_i, max over the merged members
    DrumRole role = DrumRole::none;
    std::uint64_t track = 0;     // the close mic it was taken from
    bool ghost = false;          // A_i < 0.25 * local top: never beat evidence
    bool secondary = false;      // a tom or hat hit (weight 0.25)
    int beat_used = -1;          // k when it was a y_k source, else -1
};

// y_k (18.2): the weighted median of the backbone near the rough beat.
struct BeatEvidence {
    int k = 0;
    double rough = 0.0;   // the rough pulse's beat, frames
    double y = 0.0;       // frames; meaningless when weight == 0
    double weight = 0.0;  // summed hit strength; 0: no evidence
    int sources = 0;      // hits used
};

// One window of constant tempo (18.3; report windows[]).
struct TempoWindow {
    int bar_first = 1, bar_last = 1;  // inclusive, 1-based
    int k_first = 0, k_last = 0;      // beat indices of its bounds (k_last = next window's k_first)
    double from_frame = 0.0, to_frame = 0.0;
    double bpm = 0.0;
    double period = 0.0;              // frames per beat (the slope of g)
    double confidence = 0.0;          // min(1, beats with evidence / 8) * R (beat evidence on the sixteenth)
    double phase_s = 0.0;             // g(k_first), seconds
    int hits = 0;                     // backbone hits inside, ghosts excluded
    bool usable = false;              // confidence >= 0.5: hits inside may be moved
    bool is_break = false;            // forced: the backbone is silent here
};

// The continuous piecewise-linear grid g(k) (18.3): knots at window bounds.
struct DrumGrid {
    std::vector<int> knot_k;
    std::vector<double> knot_t;  // frames
    int beats = 0;               // beat indices 0..beats-1 are on the song
    // g at a real beat position (sixteenths interpolate), linear outside.
    double at(double k) const;
    // The inverse: the real beat position of a frame.
    double position(double t) const;
    std::vector<double> beat_times() const;  // g(0) .. g(beats - 1)
    // The window index holding beat position k (-1: none).
    int window_of(double k) const;
    bool empty() const { return knot_k.size() < 2; }
};

enum class RunOverKind { rushed, on_snare };
enum class RunOverSeverity { normal, on_body, too_close };
const char* runover_kind_name(RunOverKind k);  // "rushed", "on_snare"

// 18.6. t1 the earlier hit, t2 the later (the one that ran over).
struct RunOver {
    RunOverKind kind = RunOverKind::rushed;
    int bar = 1;            // of t2, 1-based
    double beat = 1.0;      // of t2, 1-based, sixteenths as .25
    RunOverSeverity severity = RunOverSeverity::normal;
    double t1 = 0.0, t2 = 0.0;  // frames
    double interval_ms = 0.0;   // I
    double grid_ms = 0.0;       // G
    bool on_body = false;
    bool too_close = false;     // no join fits: reported, never moved
};

struct DrumAnalysis {
    bool ran = false;
    std::vector<TrackRole> roles;
    std::vector<DrumHit> hits;        // backbone and secondary, time order
    std::vector<BeatEvidence> beats;  // one per k
    std::vector<TempoWindow> windows;
    DrumGrid grid;
    std::vector<RunOver> runovers;
    std::vector<std::uint64_t> kit_members;  // the kit used (proposed when not confirmed)
    bool kit_confirmed = false;              // the operator gave --kit
    double scatter = 0.0;                    // s, frames
    double rate = 0.0;                       // the session's, frames per second
    double bar1 = 0.0;                       // frames, after the shift
    int backbone_hits = 0, ghost_hits = 0;
    std::vector<std::string> warnings;
};

using Phase2Progress = std::function<void(int done, int total)>;

// 18.1 to 18.6 over the tracks. Never edits; `cancel` may be null. An
// analysis with no drums returns ran = true, an empty grid and a warning.
DrumAnalysis analyze_drums(const std::vector<DrumTrackInput>& tracks, const SyncSettings& sync,
                           const Phase2Settings& settings, const Phase2Progress& progress,
                           const std::atomic<bool>* cancel = nullptr);

// Filled by the kit planner (P2-B) for the report's kit block (18.8).
struct KitPlanSummary {
    bool planned = false;
    std::string preset = "minimal";   // "minimal", "natural", "tight"
    int hits_moved = 0, hits_total = 0;
    double largest_shift_ms = 0.0;
    int skipped_joins = 0;
    double worst_join_level_db = 0.0, worst_join_kink = 0.0;
};

// One proposed tempo-map entry (18.4).
struct TempoEntry {
    std::int64_t at = 0;  // whole frame
    double bpm = 0.0;
    int meter = 4;
};

}  // namespace phase2
}  // namespace sonora::analyze::synctracks

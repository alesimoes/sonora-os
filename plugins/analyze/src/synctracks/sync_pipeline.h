// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks pass (ADR-0353; design brain/research/
// sync-tracks-algorithm.md section 12) over units that a renderer hands it,
// member by member. The session renderer is units.h's; tests hand it
// synthetic buffers.
//
// Pass 1, per unit: each member's flux, summed (4.5); onsets and their
// attack geometry; descriptors; the unit's decimated mono added to the mix
// and, when the unit is pitched, to the pitched mix. Then, once: the beat
// pass on the mix and the top four units, the fused tempo and its class,
// the reference (tightness and coverage, or the stop), the key from the
// pitched mix. Pass 2, per unit: rendered again (holding forty tracks at
// once would cost gigabytes), matched, fitted, joined and gated.
// Both passes run on worker threads (work_pool.h); every unit writes its
// own slot and the mix is summed in unit order, so the report is the same
// byte for byte for any thread count (I9).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/live_kit.h"
#include "synctracks/phase2/kit_stage.h"
#include "synctracks/tempo.h"
#include "synctracks/same_source.h"
#include "synctracks/unit_sync.h"

namespace sonora::analyze::synctracks {

struct UnitSpec {
    std::string name;
    std::vector<std::uint64_t> track_ids;
};

class UnitRenderer {
public:
    virtual ~UnitRenderer() = default;
    virtual double rate() const = 0;
    // Each member's audio over [0, frames) of the timeline, one buffer per
    // member, never summed: a summed pair can cancel (4.5). Called from
    // several worker threads at once, for different units.
    virtual bool render(const UnitSpec& unit, std::vector<std::vector<float>>& members, std::string& error) = 0;
};

struct SyncSettings {
    std::string reference = "auto";  // "auto", "grid", or a track id in decimal
    double max_lag_ms = 120.0;       // 20..120, the whole-unit constant lag span only
    double scan_ms = 50.0;           // 10..60, per-note scan half-width around each head (6.8)
    double strength = 1.0;           // 0..1, share of the deviation removed
    double tolerance_ms = 5.0;       // 0..30, deviations inside it are left
    double min_piece_beats = 0.75;   // 0.25..4
    bool keep_feel_all = false;
    std::vector<std::uint64_t> keep_feel;  // a unit holding one of these keeps its bias
    double session_bpm = 120.0;
    bool session_bpm_set = false;    // false: the untouched default
    int beats_per_bar = 4;
    int threads = 0;                 // workers; 0: default_sync_threads()
    // Phase 2 (design 18.7): off by default, and then nothing below changes.
    KitStageSettings kit;
};

// Wall time by stage, for the budget print-out (design section 12).
struct SyncTiming {
    double pass1_s = 0.0;        // render, flux, onsets, the mix
    double song_s = 0.0;         // beat passes, fusion, reference, key
    double pass2_s = 0.0;        // render, matching, fit, joins
    double same_source_s = 0.0;
    double total_s = 0.0;
};

struct SyncDiagnostics {
    TempoEstimate tempo;
    std::size_t reference = 0;
    double reference_tightness = 0.0;
    bool live = false;                   // the tempo came from the units' onsets (live_tempo.h)
    std::vector<std::size_t> backbone;   // live: the kit units that are the reference together
    std::vector<std::size_t> kit_members;  // live: the proposed kit, backbone included (live_kit.h)
    DrumScan drum_scan;                  // live: the drum scan, run first
    std::size_t sub_targets = 0;         // live level 2: subdivision targets from the kit's hits
    std::vector<UnitDiagnostics> units;
    std::vector<std::string> warnings;
    std::vector<std::pair<std::size_t, std::size_t>> same_source;
    std::vector<SourceLink> links;  // compressed units, 0.6 / 00.5
    std::vector<double> targets;  // grid mode: the grid used, frames
    int threads = 1;
    SyncTiming timing;
    KitStageResult kit;  // Phase 2: the kit's plan (ran == false when off)
};

// False with `error` when the pass cannot run (no unit, no reference, a
// refused grid, an unreadable file) or "cancelled".
bool run_sync(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const SyncSettings& settings,
              const std::atomic<bool>* cancel, const std::function<void(int done, int total)>& progress,
              SyncReport& out, std::string& error, SyncDiagnostics* diag = nullptr);

}  // namespace sonora::analyze::synctracks

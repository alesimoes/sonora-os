// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2 of Sync Tracks, the Qt-free half (design 18.4, 18.8): the kit
// list the operator confirms before anything is applied, the tempo map
// written as its own step outside the audio undo and the map it replaced,
// and the text of the windows, run-overs and kit figures.
//
// Why the kit is confirmed: a kit mic left out of the kit would be moved
// against the others (comb filtering on the overheads), and a reverb return
// the planner cannot know about may belong in it. So the list is shown,
// the operator ticks, confirms, and the analysis runs on exactly that list
// (`--kit`). A report whose kit is not the confirmed list is never applied.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/model/model.h"

namespace sonora::ui_sync_tracks {

// Minimal moves only the hits outside the tolerance and the run-overs, to
// the edge of the tolerance; Natural takes every hit beyond 5 ms to 20 % of
// its deviation; Tight puts them on the grid (design 18.5).
enum class KitPreset { minimal, natural, tight };
const char* kit_preset_name(KitPreset p);
bool kit_preset_from(const std::string& name, KitPreset& out);

struct KitMember {
    std::uint64_t id = 0;
    std::string role;             // the planner's; empty for a track it did not propose
    bool proposed = false;
    bool ticked = false;
    std::uint64_t linked_to = 0;  // same-source partner, moved with it
};

class KitList {
public:
    void reset();
    // Takes the report's proposal; every other audio track is listed after
    // it, unticked, so a reverb return can be added. Unconfirms.
    void propose(const analyze::SyncPhase2& p, const std::vector<std::uint64_t>& audio_tracks);
    // False for an unknown id. Any change unconfirms.
    bool tick(std::uint64_t id, bool on);
    // Refused (false) with nothing ticked.
    bool confirm();
    bool confirmed() const { return confirmed_; }
    std::vector<std::uint64_t> ticked() const;
    const std::vector<KitMember>& members() const { return members_; }
    // The report's kit (its in_kit tracks) is exactly the confirmed list.
    bool matches(const analyze::SyncPhase2& p) const;

private:
    std::vector<KitMember> members_;
    bool confirmed_ = false;
};

// Empty when the drums of `r` may be applied, else why not, for the notice.
std::string kit_apply_blocker(const analyze::SyncReport& r, const KitList& kit, bool write_map);

// The map to write: the report's proposed entries, whose beats the
// alignment targeted (`tempo_written`). Refused when the analysis did not
// target a map, since writing one then would leave the ruler and the audio
// apart.
bool sync_tempo_map(const analyze::SyncReport& r, std::vector<model::TempoEntry>& out, std::string& why);

// The grid's own map through tempo_from_beats (follow), for a report
// without proposed entries: what "Write the tempo map" would give if the
// analysis is run again with it on. Used for the count in the label.
bool sync_tempo_map_from_grid(const analyze::SyncReport& r, std::array<std::uint32_t, 2> meter,
                              std::vector<model::TempoEntry>& out, std::string& why);

// What "Restore the previous tempo" needs: the map replaced and the map
// written. Restoring is offered only while the session's map is still the
// written one; after any other tempo edit Undo Tempo is the way back.
struct TempoMemory {
    bool held = false;
    std::vector<model::TempoEntry> previous;
    std::vector<model::TempoEntry> written;
    void clear() { *this = {}; }
};
bool sync_tempo_restorable(const TempoMemory& m, const std::vector<model::TempoEntry>& now, std::string& why);

// "bars 1-24: 109.8 bpm" and the confidence; "(not used)" under 0.5.
std::string sync_window_text(const analyze::SyncTempoWindow& w);
// "one tempo fits: 110.2 bpm" for a single window, else empty.
std::string sync_one_tempo_text(const analyze::SyncPhase2& p);
// "bar 12 beat 3: run-over on the ring, 41.0 ms (grid 136.4 ms): fixed".
std::string sync_runover_text(const analyze::SyncRunOver& r);
// "Minimal: 3 of 412 hits moved, largest 25.5 ms; worst join 0.4 dB".
std::string sync_kit_figures_text(const analyze::SyncKitFigures& k);
// Usable windows (confidence at least 0.5): the N of "Write the tempo map (N windows)".
int sync_used_windows(const analyze::SyncPhase2& p);

}  // namespace sonora::ui_sync_tracks

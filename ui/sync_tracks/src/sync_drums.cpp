// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_sync_tracks/sync_drums.h"

#include <algorithm>
#include <cstdio>

#include "sonora/analyze/beat_tempo.h"

namespace sonora::ui_sync_tracks {

namespace {

std::string fmt(const char* f, double a) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}

std::vector<std::uint64_t> report_kit(const analyze::SyncPhase2& p) {
    std::vector<std::uint64_t> ids;
    for (const auto& t : p.tracks)
        if (t.in_kit) ids.push_back(t.id);
    std::sort(ids.begin(), ids.end());
    return ids;
}

}  // namespace

const char* kit_preset_name(KitPreset p) {
    switch (p) {
    case KitPreset::natural: return "natural";
    case KitPreset::tight: return "tight";
    case KitPreset::minimal: break;
    }
    return "minimal";
}

bool kit_preset_from(const std::string& name, KitPreset& out) {
    if (name == "minimal") out = KitPreset::minimal;
    else if (name == "natural") out = KitPreset::natural;
    else if (name == "tight") out = KitPreset::tight;
    else return false;
    return true;
}

void KitList::reset() {
    members_.clear();
    confirmed_ = false;
}

void KitList::propose(const analyze::SyncPhase2& p, const std::vector<std::uint64_t>& audio_tracks) {
    members_.clear();
    confirmed_ = false;
    for (const auto& t : p.tracks) {
        KitMember m;
        m.id = t.id;
        m.role = t.role;
        m.proposed = t.proposed;
        m.ticked = t.in_kit;
        m.linked_to = t.linked_to;
        members_.push_back(m);
    }
    for (auto id : audio_tracks) {
        const bool listed = std::any_of(members_.begin(), members_.end(), [id](const KitMember& m) { return m.id == id; });
        if (listed) continue;
        KitMember m;
        m.id = id;
        members_.push_back(m);
    }
}

bool KitList::tick(std::uint64_t id, bool on) {
    for (auto& m : members_) {
        if (m.id != id) continue;
        if (m.ticked != on) confirmed_ = false;
        m.ticked = on;
        return true;
    }
    return false;
}

bool KitList::confirm() {
    if (ticked().empty()) return false;
    confirmed_ = true;
    return true;
}

std::vector<std::uint64_t> KitList::ticked() const {
    std::vector<std::uint64_t> ids;
    for (const auto& m : members_)
        if (m.ticked) ids.push_back(m.id);
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool KitList::matches(const analyze::SyncPhase2& p) const { return confirmed_ && report_kit(p) == ticked(); }

std::string kit_apply_blocker(const analyze::SyncReport& r, const KitList& kit, bool write_map) {
    if (!r.has_phase2) return "This analysis did not align the drums. Analyse again with Align drums on.";
    if (!kit.confirmed()) return "Confirm the kit list first: nothing is applied to the drums until it is confirmed.";
    if (!kit.matches(r.phase2)) return "The kit list changed since this analysis. Analyse again to use the confirmed kit.";
    if (write_map && !r.phase2.tempo_written)
        return "This analysis did not target a tempo map. Analyse again with Write the tempo map on.";
    if (!write_map && r.phase2.tempo_written)
        return "This analysis targeted the tempo map it would write. Turn Write the tempo map on, or analyse again.";
    return {};
}

bool sync_tempo_map(const analyze::SyncReport& r, std::vector<model::TempoEntry>& out, std::string& why) {
    if (!r.has_phase2) return why = "the analysis did not align the drums", false;
    const auto& p = r.phase2;
    if (!p.tempo_written || p.tempo_entries.empty())
        return why = "the analysis did not target a tempo map; analyse again with Write the tempo map on", false;
    std::vector<model::TempoEntry> map;
    for (const auto& e : p.tempo_entries) {
        model::TempoEntry t;
        t.at = e.at;
        t.bpm = static_cast<float>(e.bpm);
        t.meter = {{static_cast<std::uint32_t>(e.meter), 4u}};
        map.push_back(t);
    }
    out = std::move(map);
    return true;
}

bool sync_tempo_map_from_grid(const analyze::SyncReport& r, std::array<std::uint32_t, 2> meter,
                              std::vector<model::TempoEntry>& out, std::string& why) {
    if (!r.has_phase2 || r.phase2.windows.empty()) return why = "the analysis found no tempo windows", false;
    return analyze::tempo_from_beats(r.phase2.beats, r.sample_rate, r.phase2.windows.front().bpm, 0, meter,
                                     analyze::TempoFromBeatsMode::follow, out, why);
}

bool sync_tempo_restorable(const TempoMemory& m, const std::vector<model::TempoEntry>& now, std::string& why) {
    if (!m.held) return why = "no tempo map was written from this window", false;
    if (now != m.written) return why = "the tempo was edited after it was written; use Undo Tempo", false;
    return true;
}

std::string sync_window_text(const analyze::SyncTempoWindow& w) {
    std::string s = "bars " + std::to_string(w.from_bar) + "-" + std::to_string(w.to_bar) + ": " +
                    fmt("%.1f bpm", w.bpm) + fmt(", confidence %.2f", w.confidence) + ", " +
                    std::to_string(w.hits) + " hits";
    if (w.confidence < analyze::kSyncWindowMinConfidence) s += " (not used: no hit in it moves)";
    return s;
}

std::string sync_one_tempo_text(const analyze::SyncPhase2& p) {
    if (p.windows.size() != 1) return {};
    return fmt("one tempo fits: %.1f bpm", p.windows.front().bpm);
}

std::string sync_runover_text(const analyze::SyncRunOver& r) {
    std::string kind = r.kind == "on_snare" ? "kick on the snare" : r.on_body ? "run-over on the ring" : "run-over";
    return "bar " + std::to_string(r.bar) + " beat " + fmt("%g", r.beat) + ": " + kind + ", " +
           fmt("%.1f ms", r.interval_ms) + fmt(" (grid %.1f ms): ", r.grid_ms) +
           (r.outcome == "fixed"      ? "fixed"
            : r.outcome == "detected" ? "detected (kit not confirmed)"
                                      : "too close to separate");
}

std::string sync_kit_figures_text(const analyze::SyncKitFigures& k) {
    std::string name = k.preset.empty() ? "Minimal" : k.preset;
    name[0] = static_cast<char>(name[0] - ('a' <= name[0] && name[0] <= 'z' ? 'a' - 'A' : 0));
    std::string s = name + ": " + std::to_string(k.hits_moved) + " of " + std::to_string(k.hits_total) +
                    " hits moved, largest " + fmt("%.1f ms", k.largest_shift_ms) +
                    fmt("; worst join %.1f dB", k.worst_join_level_db);
    if (k.skipped_joins > 0) s += "; " + std::to_string(k.skipped_joins) + " joins skipped";
    return s;
}

int sync_used_windows(const analyze::SyncPhase2& p) {
    return static_cast<int>(std::count_if(p.windows.begin(), p.windows.end(), [](const analyze::SyncTempoWindow& w) {
        return w.confidence >= analyze::kSyncWindowMinConfidence;
    }));
}

}  // namespace sonora::ui_sync_tracks

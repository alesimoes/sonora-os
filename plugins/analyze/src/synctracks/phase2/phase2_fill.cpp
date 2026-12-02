// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/phase2_fill.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::synctracks::phase2 {

namespace {

std::int64_t whole(double v) { return std::isfinite(v) ? static_cast<std::int64_t>(std::llround(v)) : 0; }

}  // namespace

std::vector<TempoEntry> proposed_tempo_entries(const DrumAnalysis& a, int meter) {
    std::vector<TempoEntry> out;
    for (const TempoWindow& w : a.windows) {
        if (!(w.bpm > 0.0)) continue;
        TempoEntry e;
        e.at = whole(w.from_frame);
        e.bpm = double(static_cast<float>(w.bpm));
        e.meter = meter;
        if (!out.empty() && out.back().bpm == e.bpm) continue;
        out.push_back(e);
    }
    return out;
}

std::vector<double> map_beats(const DrumAnalysis& a, const std::vector<TempoEntry>& entries) {
    std::vector<double> out;
    if (entries.empty() || a.rate <= 0.0) return a.grid.beat_times();
    // Each entry's beats run from its own `at`; the beat index an entry
    // starts on is the grid's beat nearest that frame.
    std::vector<int> start_k;
    for (const TempoEntry& e : entries) start_k.push_back(int(std::lround(a.grid.position(double(e.at)))));
    for (int k = 0; k < a.grid.beats; ++k) {
        std::size_t j = 0;
        while (j + 1 < entries.size() && start_k[j + 1] <= k) ++j;
        const double period = 60.0 * a.rate / double(static_cast<float>(entries[j].bpm));
        out.push_back(double(entries[j].at) + (k - start_k[j]) * period);
    }
    return out;
}

SyncPhase2 phase2_block(const DrumAnalysis& a, int meter, bool tempo_written) {
    SyncPhase2 p;
    for (const TrackRole& r : a.roles) {
        SyncDrumTrack t;
        t.id = r.id;
        t.role = drum_role_name(r.role);
        t.proposed = r.proposed;
        t.in_kit = r.in_kit;
        t.linked_to = r.linked_to;
        p.tracks.push_back(t);
    }
    p.backbone_hits = a.backbone_hits;
    p.ghost_hits = a.ghost_hits;
    p.scatter_ms = a.rate > 0.0 ? 1000.0 * a.scatter / a.rate : 0.0;
    for (const TempoWindow& w : a.windows) {
        SyncTempoWindow o;
        o.from_bar = w.bar_first;
        o.to_bar = w.bar_last;
        o.from_frame = whole(w.from_frame);
        o.to_frame = whole(w.to_frame);
        o.bpm = w.bpm;
        o.confidence = std::max(0.0, std::min(1.0, w.confidence));
        o.hits = w.hits;
        p.windows.push_back(o);
    }
    const std::vector<TempoEntry> entries = proposed_tempo_entries(a, meter);
    for (const TempoEntry& e : entries) p.tempo_entries.push_back({e.at, e.bpm, e.meter});
    p.tempo_written = tempo_written;
    for (double b : tempo_written ? map_beats(a, entries) : a.grid.beat_times()) p.beats.push_back(whole(b));
    for (const RunOver& r : a.runovers) {
        SyncRunOver o;
        o.frame = whole(r.t2);
        o.bar = r.bar;
        o.beat = r.beat;
        o.kind = runover_kind_name(r.kind);
        o.on_body = r.on_body;
        o.interval_ms = r.interval_ms;
        o.grid_ms = r.grid_ms;
        // "detected" until the planner resolves it ("fixed"); a pair with no room is never moved.
        o.outcome = r.too_close ? "too_close" : "detected";
        p.runovers.push_back(o);
    }
    return p;
}

}  // namespace sonora::analyze::synctracks::phase2

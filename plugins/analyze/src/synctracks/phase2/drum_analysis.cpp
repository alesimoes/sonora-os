// SPDX-License-Identifier: GPL-3.0-or-later
//
// analyze_drums: design 18.1 to 18.6 in order. Measurement only; the kit
// planner (kit_plan.*) turns it into shifts.
#include <algorithm>
#include <cstdio>

#include "synctracks/phase2/drum_beats.h"
#include "synctracks/phase2/drum_roles.h"
#include "synctracks/phase2/drum_runover.h"
#include "synctracks/phase2/drum_windows.h"
#include "synctracks/sync_pipeline.h"

namespace sonora::analyze::synctracks::phase2 {

namespace {

bool cancelled(const std::atomic<bool>* c) { return c && c->load(); }

std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

}  // namespace

DrumAnalysis analyze_drums(const std::vector<DrumTrackInput>& tracks, const SyncSettings& sync, const Phase2Settings& set,
                           const Phase2Progress& progress, const std::atomic<bool>* cancel) {
    DrumAnalysis out;
    const double rate = set.rate;
    const int bpb = std::max(1, set.beats_per_bar);
    const int total = int(tracks.size()) + 3;
    int done = 0;
    auto step = [&] {
        if (progress) progress(++done, total);
    };

    std::vector<TrackHits> hits(tracks.size());
    out.roles.resize(tracks.size());
    double end_frame = 0.0;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        std::string name = tracks[i].name;
        for (const auto& n : set.track_names)
            if (n.first == tracks[i].id && !n.second.empty()) name = n.second;
        if (!track_role(tracks[i], name, rate, cancel, out.roles[i], hits[i]) || cancelled(cancel)) return out;
        end_frame = std::max(end_frame, double(tracks[i].audio.size()));
        step();
    }
    out.kit_members = kit_membership(out.roles, hits, set, sync.max_lag_ms * rate / 1000.0, out.kit_confirmed);
    out.ran = true;
    out.rate = rate;

    out.hits = backbone_hits(out.roles, hits, rate);
    for (const DrumHit& h : out.hits) {
        if (h.secondary) continue;
        if (h.ghost) ++out.ghost_hits;
        else ++out.backbone_hits;
    }
    const double period = pulse_period(out.hits, rate, set.session_bpm);
    if (period <= 0.0) {
        out.warnings.push_back("phase 2: no kick or snare found in the kit; no windows");
        return out;
    }
    double bar1 = first_bar(out.hits, period, rate);
    bar1 += set.bar1_shift * period;
    if (bar1 < 0.0) {
        out.warnings.push_back("phase 2: bar 1 shifted before the session start; kept at the first beat inside it");
        while (bar1 < 0.0) bar1 += period;
    }
    out.bar1 = bar1;
    out.beats = track_beats(out.hits, bar1, period, rate, bpb, end_frame);
    step();
    if (cancelled(cancel)) return out;
    out.scatter = beat_scatter(out.beats, rate);
    const WindowCut cut = cut_windows(out.beats, bpb, out.scatter);
    out.grid = fit_grid(out.beats, cut, out.scatter);
    out.windows = describe_windows(out.grid, cut, out.beats, out.hits, rate, bpb);
    step();
    if (cancelled(cancel)) return out;
    const AudioOf audio = [&tracks](std::uint64_t id) -> const std::vector<float>* {
        for (const auto& t : tracks)
            if (t.id == id) return &t.audio;
        return nullptr;
    };
    out.runovers = find_runovers(out.hits, out.grid, rate, bpb, audio);
    step();
    if (!out.kit_confirmed) out.warnings.push_back("phase 2: the kit list is proposed; confirm it (--kit) before applying");
    if (out.windows.size() == 1)
        out.warnings.push_back(fmt("phase 2: one tempo fits: %.1f bpm", out.windows.front().bpm));
    for (const auto& w : out.windows)
        if (!w.usable) out.warnings.push_back(fmt("phase 2: bars %.0f-%.0f: confidence under 0.5, not used", w.bar_first, w.bar_last));
    return out;
}

}  // namespace sonora::analyze::synctracks::phase2

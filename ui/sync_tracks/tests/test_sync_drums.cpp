// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2 of Sync Tracks, the Qt-free half (design 18.4, 18.8): the report's
// Phase 2 block through the strict reader (schema 2 with it, schema 1 still
// read, unknown keys and a stray block refused), the runner's Phase 2 flags
// (absent while it is off), the kit list the operator confirms, the apply
// blockers, the map to write and when it may be restored, and the texts.
#include <cstdio>
#include <string>

#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/ui_sync_tracks/sync_drums.h"
#include "sonora/ui_sync_tracks/sync_job.h"

using namespace sonora;
using namespace sonora::ui_sync_tracks;

namespace {

int g_failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                                 \
        }                                                                                 \
    } while (0)

analyze::SyncReport base_report() {
    analyze::SyncReport r;
    r.sample_rate = 48000;
    r.frames = 48000 * 80;
    r.reference_mode = "auto";
    r.tempo_found = true;
    r.bpm = 110.0;
    r.bpm_confidence = 0.9;
    r.session_bpm = 120.0;
    return r;
}

// Two windows, 24 + 16 bars; kick 3 and snare 4 proposed, overhead 5 linked to nothing.
analyze::SyncReport phase2_report(bool written) {
    analyze::SyncReport r = base_report();
    r.has_phase2 = true;
    auto& p = r.phase2;
    p.tracks = {{3, "kick", true, true, 0}, {4, "snare", true, true, 0}, {5, "overhead", false, false, 0}};
    p.backbone_hits = 300;
    p.ghost_hits = 40;
    p.scatter_ms = 8.0;
    p.windows = {{1, 24, 0, 2'500'000, 109.75, 0.9, 190}, {25, 40, 2'500'000, 3'900'000, 111.5, 0.8, 120}};
    for (int k = 0; k < 8; ++k) p.beats.push_back(std::int64_t(k) * 26'000);
    p.kit = {"minimal", 3, 412, 25.5, 0, 0.4, 1.2};
    p.runovers = {{1'300'000, 12, 3, "rushed", true, 41.0, 136.4, "fixed"},
                  {2'000'000, 20, 2, "on_snare", false, 12.0, 0.0, "too_close"}};
    p.tempo_entries = {{0, 109.75, 4}, {2'500'000, 111.5, 4}};
    p.tempo_written = written;
    return r;
}

void test_reader_round_trip_and_strictness() {
    std::string json, why;
    analyze::SyncReport in = phase2_report(true), out;
    CHECK(analyze::sync_report_to_json(in, json, why));
    CHECK(json.find("\"schema\": 2") != std::string::npos);
    CHECK(analyze::parse_sync_report(json, out, why));
    CHECK(out.has_phase2 && out.phase2.windows.size() == 2 && out.phase2.runovers.size() == 2);
    CHECK(out.phase2.windows[1].from_bar == 25 && out.phase2.windows[1].to_frame == 3'900'000);
    CHECK(out.phase2.runovers[0].on_body && out.phase2.runovers[1].outcome == "too_close");
    CHECK(out.phase2.tracks[2].role == "overhead" && !out.phase2.tracks[2].in_kit);
    CHECK(out.phase2.tempo_written && out.phase2.tempo_entries[1].at == 2'500'000);
    CHECK(float(out.phase2.tempo_entries[1].bpm) == 111.5f);
    CHECK(out.phase2.kit.preset == "minimal" && out.phase2.kit.hits_total == 412);

    // Without Phase 2 the report is schema 1 and has no block (D16).
    std::string v1;
    CHECK(analyze::sync_report_to_json(base_report(), v1, why));
    CHECK(v1.find("\"schema\": 1") != std::string::npos && v1.find("phase2") == std::string::npos);
    analyze::SyncReport back;
    CHECK(analyze::parse_sync_report(v1, back, why) && !back.has_phase2);

    // Strict: an unknown key inside the block, a block in schema 1, schema 2 without it.
    std::string bad = json;
    bad.replace(bad.find("\"scatter_ms\""), 12, "\"scatter_xx\"");
    CHECK(!analyze::parse_sync_report(bad, back, why));
    std::string stray = json;
    stray.replace(stray.find("\"schema\": 2"), 11, "\"schema\": 1");
    CHECK(!analyze::parse_sync_report(stray, back, why));
    std::string missing = v1;
    missing.replace(missing.find("\"schema\": 1"), 11, "\"schema\": 2");
    CHECK(!analyze::parse_sync_report(missing, back, why));
    std::string three = v1;
    three.replace(three.find("\"schema\": 1"), 11, "\"schema\": 3");
    CHECK(!analyze::parse_sync_report(three, back, why));

    // Windows must tile the song; an unknown outcome is refused.
    analyze::SyncReport gap = phase2_report(true);
    gap.phase2.windows[1].from_bar = 26;
    CHECK(!analyze::sync_report_to_json(gap, json, why));
    analyze::SyncReport odd = phase2_report(true);
    odd.phase2.runovers[0].outcome = "maybe";
    CHECK(!analyze::sync_report_valid(odd, why));
}

void test_args() {
    SyncJobRequest r;
    r.session_path = "/s";
    auto a = sync_job_args(r, "/r.json");
    for (const auto& s : a) CHECK(s.rfind("--align", 0) != 0 && s != "--kit" && s != "--write-tempo-map");
    r.align_drums = true;
    r.kit_preset = "tight";
    r.kit = {3, 4, 9};
    r.write_tempo_map = true;
    a = sync_job_args(r, "/r.json");
    auto after = [&a](const std::string& flag) {
        for (std::size_t i = 0; i + 1 < a.size(); ++i)
            if (a[i] == flag) return a[i + 1];
        return std::string("<none>");
    };
    CHECK(after("--kit-preset") == "tight");
    CHECK(after("--kit") == "3,4,9");
    bool align = false, map = false;
    for (const auto& s : a) {
        align |= s == "--align-drums";
        map |= s == "--write-tempo-map";
    }
    CHECK(align && map);
}

void test_kit_list() {
    const analyze::SyncReport r = phase2_report(false);
    KitList k;
    k.propose(r.phase2, {3, 4, 5, 9});
    CHECK(k.members().size() == 4);  // the reverb return 9 is listed, unticked
    CHECK(k.members()[3].id == 9 && !k.members()[3].ticked && !k.members()[3].proposed);
    CHECK(!k.confirmed() && !k.matches(r.phase2));
    CHECK(!kit_apply_blocker(r, k, false).empty());
    CHECK(k.confirm() && k.matches(r.phase2));
    CHECK(kit_apply_blocker(r, k, false).empty());
    CHECK(k.tick(9, true) && !k.confirmed());  // a change unconfirms
    CHECK(k.confirm() && !k.matches(r.phase2));  // the report's kit is not the list now
    CHECK(!kit_apply_blocker(r, k, false).empty());
    CHECK(!k.tick(77, true));
    CHECK(k.tick(3, false) && k.tick(4, false) && k.tick(9, false) && !k.confirm());  // nothing ticked
    KitPreset p = KitPreset::minimal;
    CHECK(kit_preset_from("natural", p) && p == KitPreset::natural && std::string(kit_preset_name(p)) == "natural");
    CHECK(!kit_preset_from("loose", p));
}

void test_tempo_map_and_restore() {
    std::vector<model::TempoEntry> map;
    std::string why;
    CHECK(!sync_tempo_map(phase2_report(false), map, why));  // not targeted: refused
    CHECK(sync_tempo_map(phase2_report(true), map, why) && map.size() == 2);
    CHECK(map[0].at == 0 && map[1].at == 2'500'000 && map[1].bpm == 111.5f);
    KitList k;
    const auto r = phase2_report(true);
    k.propose(r.phase2, {});
    CHECK(k.confirm());
    CHECK(!kit_apply_blocker(r, k, false).empty());  // targeted the map, box off
    CHECK(kit_apply_blocker(r, k, true).empty());

    TempoMemory m;
    CHECK(!sync_tempo_restorable(m, map, why));
    m.held = true;
    m.previous = {model::TempoEntry{}};
    m.written = map;
    CHECK(sync_tempo_restorable(m, map, why));
    auto edited = map;
    edited[1].bpm = 112.0f;
    CHECK(!sync_tempo_restorable(m, edited, why));
}

void test_texts() {
    const auto r = phase2_report(false);
    CHECK(sync_window_text(r.phase2.windows[0]) == "bars 1-24: 109.8 bpm, confidence 0.90, 190 hits");
    analyze::SyncTempoWindow low = r.phase2.windows[0];
    low.confidence = 0.3;
    CHECK(sync_window_text(low).find("not used") != std::string::npos);
    CHECK(sync_one_tempo_text(r.phase2).empty());
    analyze::SyncPhase2 one = r.phase2;
    one.windows.resize(1);
    CHECK(sync_one_tempo_text(one) == "one tempo fits: 109.8 bpm");
    CHECK(sync_runover_text(r.phase2.runovers[0]) == "bar 12 beat 3: run-over on the ring, 41.0 ms (grid 136.4 ms): fixed");
    CHECK(sync_runover_text(r.phase2.runovers[1]).find("too close to separate") != std::string::npos);
    // No kit confirmed yet: the analysis reports "detected", the reader keeps it.
    analyze::SyncReport seen = phase2_report(false);
    seen.phase2.runovers[0].outcome = "detected";
    std::string seen_json, seen_why;
    analyze::SyncReport seen_back;
    CHECK(analyze::sync_report_to_json(seen, seen_json, seen_why));
    CHECK(analyze::parse_sync_report(seen_json, seen_back, seen_why));
    CHECK(seen_back.phase2.runovers[0].outcome == "detected");
    CHECK(sync_runover_text(seen_back.phase2.runovers[0]).find("detected (kit not confirmed)") != std::string::npos);
    CHECK(sync_kit_figures_text(r.phase2.kit) == "Minimal: 3 of 412 hits moved, largest 25.5 ms; worst join 0.4 dB");
    CHECK(sync_used_windows(r.phase2) == 2);
}

}  // namespace

int main() {
    test_reader_round_trip_and_strictness();
    test_args();
    test_kit_list();
    test_tempo_map_and_restore();
    test_texts();
    if (g_failures) std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}

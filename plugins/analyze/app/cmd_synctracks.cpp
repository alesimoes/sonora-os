// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK]
//                [--tracks ID,...] [--max-lag MS] [--scan MS] [--strength 0..1] [--tolerance MS]
//                [--keep-feel all|ID,...] [--min-piece-beats B] [--threads N] [--timing]
//                [--out report.json]   (ADR-0353)
//                [--align-drums [--kit-preset minimal|natural|tight] [--kit ID,...]
//                 [--write-tempo-map] [--bar1-shift N] [--no-link]]   (design 18)
//
// --align-drums adds the Phase 2 block "phase2" (design 18.8): the drum
// roles, the proposed kit, the tempo windows, the grid's beats and the
// run-over kicks. Only with --kit (the list the operator confirmed) is the
// kit planned and edited: its tracks become one unit, the kit stage moves
// its heads and every other unit follows them (18.7). --write-tempo-map
// marks the map as written and reports that map's beats (the window writes
// it). Without --align-drums the report is byte for byte v1's (D16).
//
// Reads the session (never writes it), renders every audio track's unit
// member by member, measures how far each one's notes sit from the reference, and
// writes the report: tempo, key, and per unit its stretches, offsets and
// joins. The edit itself is the interface's, built from the report on the
// session as it is when the operator applies it.
//
// Exit (ADR-0046): 0 written, 1 failed, 2 usage, 130 cancelled with no file
// written. Progress lines "sync-tracks: step N of M" go to stderr, from the
// calling thread in step order whatever the worker count; --timing adds
// one "sync-tracks: timing ..." line with the wall time by stage.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "bed_render.h"
#include "commands.h"
#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/phase2/drum_inputs.h"
#include "synctracks/phase2/kit_input.h"
#include "synctracks/phase2/kit_report.h"
#include "synctracks/phase2/phase2_fill.h"
#include "synctracks/sync_pipeline.h"
#include "synctracks/units.h"

namespace sonora::analyze::app {

namespace {

int sync_usage() {
    std::fputs("usage: sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK] [--tracks ID,...] "
               "[--max-lag MS] [--scan MS] [--strength 0..1] [--tolerance MS] [--keep-feel all|ID,...] [--min-piece-beats B] "
               "[--threads N] [--timing] [--out report.json] [--align-drums [--kit-preset minimal|natural|tight] [--kit ID,...] [--write-tempo-map] [--bar1-shift N] [--no-link]]\n",
               stderr);
    return 2;
}

bool parse_ids(const std::string& text, std::vector<std::uint64_t>& out) {
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) {
        if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos) return false;
        out.push_back(std::strtoull(part.c_str(), nullptr, 10));
    }
    return !out.empty();
}

int fail(const std::string& why) {
    std::fprintf(stderr, "sonora-analyze: %s\n", why.c_str());
    return why == "cancelled" ? 130 : 1;
}

}  // namespace

int run_sync_tracks_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    std::string session, out_path;
    std::vector<std::uint64_t> only;
    synctracks::SyncSettings set;
    // The CLI's and the window's default scan (owner, 2026-12-02); the
    // analysis's own default stays 50 for the validation scenarios.
    set.scan_ms = 80.0;
    bool timing = false;
    bool align_drums = false, write_map = false;
    synctracks::KitPreset preset = synctracks::KitPreset::minimal;
    synctracks::phase2::Phase2Settings p2;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--timing") {
            timing = true;
            continue;
        }
        if (args[i] == "--align-drums") {
            align_drums = true;
            continue;
        }
        if (args[i] == "--write-tempo-map") {
            write_map = true;
            continue;
        }
        if (args[i] == "--no-link") {
            p2.link_same_source = false;
            continue;
        }
        if (i + 1 >= args.size()) return sync_usage();
        const std::string& a = args[i];
        const std::string& v = args[++i];
        if (a == "--session") session = v;
        else if (a == "--out") out_path = v;
        else if (a == "--reference") set.reference = v;
        else if (a == "--tracks") {
            if (!parse_ids(v, only)) return sync_usage();
        } else if (a == "--max-lag") {
            set.max_lag_ms = std::strtod(v.c_str(), nullptr);
            if (!(set.max_lag_ms >= 20.0 && set.max_lag_ms <= 120.0)) return sync_usage();
        } else if (a == "--scan") {
            set.scan_ms = std::strtod(v.c_str(), nullptr);
            if (!(set.scan_ms >= 20.0 && set.scan_ms <= 150.0)) return sync_usage();
        } else if (a == "--strength") {
            set.strength = std::strtod(v.c_str(), nullptr);
            if (!(set.strength >= 0.0 && set.strength <= 1.0)) return sync_usage();
        } else if (a == "--tolerance") {
            set.tolerance_ms = std::strtod(v.c_str(), nullptr);
            if (!(set.tolerance_ms >= 0.0 && set.tolerance_ms <= 30.0)) return sync_usage();
        } else if (a == "--min-piece-beats") {
            set.min_piece_beats = std::strtod(v.c_str(), nullptr);
            if (!(set.min_piece_beats >= 0.25 && set.min_piece_beats <= 4.0)) return sync_usage();
        } else if (a == "--threads") {
            set.threads = std::atoi(v.c_str());
            if (set.threads < 1 || set.threads > 64) return sync_usage();
        } else if (a == "--kit") {
            if (!parse_ids(v, p2.kit_ids)) return sync_usage();
        } else if (a == "--kit-preset") {
            if (v == "minimal") preset = synctracks::KitPreset::minimal;
            else if (v == "natural") preset = synctracks::KitPreset::natural;
            else if (v == "tight") preset = synctracks::KitPreset::tight;
            else return sync_usage();
        } else if (a == "--bar1-shift") {
            char* end = nullptr;
            const long n = std::strtol(v.c_str(), &end, 10);
            if (v.empty() || *end != '\0' || n < -64 || n > 64) return sync_usage();
            p2.bar1_shift = int(n);
        } else if (a == "--keep-feel") {
            if (v == "all") set.keep_feel_all = true;
            else if (!parse_ids(v, set.keep_feel)) return sync_usage();
        } else return sync_usage();
    }
    if (session.empty()) return sync_usage();
    if (!align_drums && (!p2.kit_ids.empty() || p2.bar1_shift != 0 || !p2.link_same_source || write_map ||
                         preset != synctracks::KitPreset::minimal))
        return sync_usage();

    std::string error;
    vocalglue::SessionBedRenderer bed;
    if (!bed.load(session, error)) return fail(error);
    auto units = synctracks::session_units(bed.snapshot(), only);
    set.session_bpm = synctracks::session_bpm(bed.snapshot());
    set.session_bpm_set = synctracks::session_bpm_set(bed.snapshot());
    set.beats_per_bar = synctracks::session_beats_per_bar(bed.snapshot());
    synctracks::SessionUnitRenderer renderer(bed);
    SyncReport report;
    auto progress = [](int done, int total) { std::fprintf(stderr, "sync-tracks: step %d of %d\n", done, total); };
    synctracks::SyncDiagnostics diag;
    // Phase 2 (design 18). Without a confirmed kit it only measures, on
    // every track alone; with --kit the kit stage inside run_sync analyses
    // the kit unit again on its mics and plans it (18.7).
    synctracks::phase2::DrumAnalysis drums;
    auto kept = std::make_shared<synctracks::phase2::DrumAnalysis>();
    if (align_drums) {
        const model::Snapshot& snap = bed.snapshot();
        auto name_of = [&snap](std::uint64_t id) -> std::string {
            if (snap.edit)
                for (const auto& t : snap.edit->tracks)
                    if (std::uint64_t(t->id) == id) return t->name;
            return {};
        };
        p2.rate = renderer.rate();
        p2.beats_per_bar = set.beats_per_bar;
        p2.session_bpm = set.session_bpm_set ? set.session_bpm : 0.0;
        for (const auto& u : units)
            for (auto id : u.track_ids) p2.track_names.emplace_back(id, name_of(id));
        // Every group, active or not: its name is what the operator called
        // those tracks, which proposes the kit (kit_names.h).
        if (snap.edit)
            for (const model::Group& g : snap.edit->groups)
                for (model::Id m : g.members) p2.track_groups.emplace_back(std::uint64_t(m), g.name);
        if (p2.kit_ids.empty()) {
            std::vector<synctracks::phase2::DrumTrackInput> inputs;
            if (!synctracks::phase2::render_drum_inputs(renderer, units, &cancel, inputs, error, name_of)) return fail(error);
            auto p2_progress = [](int done, int total) { std::fprintf(stderr, "sync-tracks: drums %d of %d\n", done, total); };
            drums = synctracks::phase2::analyze_drums(inputs, set, p2, p2_progress, &cancel);
            if (cancel.load()) return 130;
        } else {
            synctracks::phase2::kit_as_one_unit(units, p2.kit_ids);
            set.kit.align = true;
            set.kit.preset = preset;
            set.kit.tolerance_ms = set.tolerance_ms;
            set.kit.scan_ms = set.scan_ms;
            set.kit.kit_ids = p2.kit_ids;
            set.kit.track_names = p2.track_names;
            set.kit.analyse = synctracks::drum_kit_analysis(std::make_shared<const synctracks::SyncSettings>(set), p2, kept);
        }
    }
    if (!synctracks::run_sync(renderer, units, set, &cancel, progress, report, error, &diag)) return fail(error);
    if (timing)
        std::fprintf(stderr, "sync-tracks: timing threads %d pass1 %.2f s song %.2f s pass2 %.2f s same-source %.2f s total %.2f s\n",
                     diag.threads, diag.timing.pass1_s, diag.timing.song_s, diag.timing.pass2_s, diag.timing.same_source_s,
                     diag.timing.total_s);
    if (cancel.load()) return 130;
    for (const std::string& line : synctracks::drum_scan_lines(diag.drum_scan)) std::fprintf(stderr, "sync-tracks: %s\n", line.c_str());

    std::string text;
    if (align_drums) {
        const synctracks::phase2::DrumAnalysis& a = p2.kit_ids.empty() ? drums : *kept;
        report.phase2 = synctracks::phase2::phase2_block(a, set.beats_per_bar, write_map);
        report.phase2.kit.preset = synctracks::kit_preset_name(preset);
        if (diag.kit.ran) synctracks::kit_report(diag.kit.plan, renderer.rate(), report.phase2);
        report.has_phase2 = true;
    }
    if (!sync_report_to_json(report, text, error)) return fail(error);
    if (out_path.empty()) {
        std::cout << text;
        return 0;
    }
    std::ofstream f(out_path, std::ios::binary);
    f << text;
    if (!f) return fail(out_path + ": cannot write the report");
    return 0;
}

}  // namespace sonora::analyze::app

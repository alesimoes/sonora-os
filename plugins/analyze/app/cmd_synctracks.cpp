// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK]
//                [--tracks ID,...] [--max-lag MS] [--scan MS] [--strength 0..1] [--tolerance MS]
//                [--keep-feel all|ID,...] [--min-piece-beats B] [--threads N] [--timing]
//                [--out report.json]   (ADR-0353)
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
#include <sstream>
#include <string>
#include <vector>

#include "bed_render.h"
#include "commands.h"
#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/sync_pipeline.h"
#include "synctracks/units.h"

namespace sonora::analyze::app {

namespace {

int sync_usage() {
    std::fputs("usage: sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK] [--tracks ID,...] "
               "[--max-lag MS] [--scan MS] [--strength 0..1] [--tolerance MS] [--keep-feel all|ID,...] [--min-piece-beats B] "
               "[--threads N] [--timing] [--out report.json]\n",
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
    bool timing = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--timing") {
            timing = true;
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
            if (!(set.scan_ms >= 10.0 && set.scan_ms <= 60.0)) return sync_usage();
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
        } else if (a == "--keep-feel") {
            if (v == "all") set.keep_feel_all = true;
            else if (!parse_ids(v, set.keep_feel)) return sync_usage();
        } else return sync_usage();
    }
    if (session.empty()) return sync_usage();

    std::string error;
    vocalglue::SessionBedRenderer bed;
    if (!bed.load(session, error)) return fail(error);
    const auto units = synctracks::session_units(bed.snapshot(), only);
    set.session_bpm = synctracks::session_bpm(bed.snapshot());
    set.session_bpm_set = synctracks::session_bpm_set(bed.snapshot());
    set.beats_per_bar = synctracks::session_beats_per_bar(bed.snapshot());
    synctracks::SessionUnitRenderer renderer(bed);
    SyncReport report;
    auto progress = [](int done, int total) { std::fprintf(stderr, "sync-tracks: step %d of %d\n", done, total); };
    synctracks::SyncDiagnostics diag;
    if (!synctracks::run_sync(renderer, units, set, &cancel, progress, report, error, &diag)) return fail(error);
    if (timing)
        std::fprintf(stderr, "sync-tracks: timing threads %d pass1 %.2f s song %.2f s pass2 %.2f s same-source %.2f s total %.2f s\n",
                     diag.threads, diag.timing.pass1_s, diag.timing.song_s, diag.timing.pass2_s, diag.timing.same_source_s,
                     diag.timing.total_s);
    if (cancel.load()) return 130;

    std::string text;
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

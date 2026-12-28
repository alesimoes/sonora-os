// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze drum-kit (ADR-0400): kits for AS Drum Trigger.
//
//   import    a kit from hits the user already has as WAV files. No song, no
//             separator. Complete.
//   analyze, audition, build
//             a kit cut out of a song or a drum track, through the
//             `sonora.drum_hits/1` document (drumkit/hit_doc.h). Not here
//             yet: exit 1.
#include <cstdio>
#include <string>
#include <vector>

#include "commands.h"
#include "sonora/drumkit/hit_import.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/drumkit/kit_library.h"

namespace sonora::analyze::app {

namespace {

int usage() {
    std::fputs("usage: sonora-analyze drum-kit import --name NAME [--kick FILE]... [--snare FILE]... [--note TEXT]\n"
               "                               (--out kit.askit | --save [--replace])\n"
               "         --save puts the kit in this computer's kit folder, where AS Drum Trigger lists it.\n"
               "         Several files of one drum are played in turn.\n"
               "       sonora-analyze drum-kit analyze <audio> --kind mix|drums|kick|snare [--region S:E]\n"
               "                               [--separate auto|model|none] --work DIR --out hits.json\n"
               "       sonora-analyze drum-kit audition --hits hits.json --id N|composite-kick|composite-snare --out x.wav\n"
               "       sonora-analyze drum-kit build --hits hits.json --name NAME (--out kit.askit | --save [--replace])\n",
               stderr);
    return 2;
}

struct ImportArgs {
    std::string name, note, out;
    std::vector<drumkit::HitFile> files;
    bool save = false, replace = false;
};

bool parse_import(const std::vector<std::string>& args, ImportArgs& a) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& k = args[i];
        if (k == "--save") {
            a.save = true;
            continue;
        }
        if (k == "--replace") {
            a.replace = true;
            continue;
        }
        if (i + 1 >= args.size()) return false;
        const std::string& v = args[++i];
        if (k == "--name") a.name = v;
        else if (k == "--note") a.note = v;
        else if (k == "--out") a.out = v;
        else if (k == "--kick") a.files.push_back({v, drumkit::Drum::Kick});
        else if (k == "--snare") a.files.push_back({v, drumkit::Drum::Snare});
        else return false;
    }
    // Exactly one destination, and --replace only means something in the folder.
    return !a.name.empty() && !a.files.empty() && a.save == a.out.empty() && (a.save || !a.replace);
}

int run_import(const std::vector<std::string>& args) {
    ImportArgs a;
    if (!parse_import(args, a)) return usage();
    drumkit::DrumKit kit;
    std::vector<drumkit::HitImportReport> reports;
    std::string error;
    bool ok = drumkit::import_hits(a.name, a.note, a.files, kit, reports, error);
    std::string path = a.out;
    if (ok && a.save) {
        bool taken = false;
        ok = drumkit::save_kit(drumkit::system_kit_folders(), kit, a.replace, path, taken, error);
        if (taken) error += " (--replace overwrites it)";
    } else if (ok) {
        ok = drumkit::write_kit(path, kit, error);
    }
    if (!ok) {
        std::fprintf(stderr, "sonora-analyze: drum-kit import: %s\n", error.c_str());
        return 1;
    }
    for (const drumkit::HitImportReport& r : reports) {
        if (r.resampled) std::printf("%s: converted from %u Hz\n", r.path.c_str(), static_cast<unsigned>(r.source_rate));
        if (r.lead_cut_ms > 0.0) std::printf("%s: %.1f ms before the hit cut\n", r.path.c_str(), r.lead_cut_ms);
        if (r.tail_cut_ms > 0.0) std::printf("%s: %.1f ms after the first second cut\n", r.path.c_str(), r.tail_cut_ms);
    }
    std::printf("%s\n", path.c_str());
    return 0;
}

}  // namespace

int run_drum_kit_command(const std::vector<std::string>& args, const std::atomic<bool>&) {
    if (args.empty()) return usage();
    if (args[0] == "import") return run_import(args);
    if (args[0] == "analyze" || args[0] == "audition" || args[0] == "build") {
        std::fprintf(stderr, "sonora-analyze: drum-kit %s: not implemented\n", args[0].c_str());
        return 1;
    }
    return usage();
}

}  // namespace sonora::analyze::app

// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze drum-kit (ADR-0400): kits for AS Drum Trigger.
//
//   import    a kit from hits the user already has as WAV files. No song, no
//             separator. Complete.
//   analyze, audition, build
//             a kit cut out of a song or a drum track, through the
//             `sonora.drum_hits/1` document (app/drum_kit_extract_cli.h).
#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "commands.h"
#include "drum_kit_extract_cli.h"
#include "sonora/drumkit/hit_import.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/drumkit/kit_library.h"

namespace sonora::analyze::app {

namespace {

int usage() {
    std::fputs("usage: sonora-analyze drum-kit import --name NAME [--kick FILE]... [--snare FILE]... [--high-tom FILE]...\n"
               "                               [--mid-tom FILE]... [--floor-tom FILE]... [--note TEXT]\n"
               "                               (--out kit.askit | --save [--replace])\n"
               "         --save puts the kit in this computer's kit folder, where AS Drum Trigger lists it.\n"
               "         Several files of one drum are played in turn.\n"
               "       sonora-analyze drum-kit analyze <audio> --kind KIND [--region S:E]\n"
               "                               [--separate auto|model|none] --work DIR --out hits.json\n"
               "         KIND: mix or drums (kick and snare are looked for), or one drum's own track or\n"
               "         region: kick, snare, high_tom, mid_tom, floor_tom. Toms are not found in a mix.\n"
               "       sonora-analyze drum-kit audition --hits hits.json --id N|composite-DRUM --out x.wav\n"
               "       sonora-analyze drum-kit build --hits hits.json --name NAME (--out kit.askit | --save [--replace])\n",
               stderr);
    return 2;
}

struct ImportArgs {
    std::string name, note, out;
    std::vector<drumkit::HitFile> files;
    bool save = false, replace = false;
};

// "--floor-tom FILE" and the like: the drum's word, with dashes.
bool add_hit_file(const std::string& option, const std::string& path, std::vector<drumkit::HitFile>& files) {
    if (option.compare(0, 2, "--") != 0) return false;
    std::string word = option.substr(2);
    std::replace(word.begin(), word.end(), '-', '_');
    drumkit::HitFile file;
    if (!drumkit::drum_from_word(word, file.drum)) return false;
    file.path = path;
    files.push_back(std::move(file));
    return true;
}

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
        else if (!add_hit_file(k, v, a.files)) return false;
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

int run_drum_kit_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    if (args.empty()) return usage();
    if (args[0] == "import") return run_import(args);
    if (args[0] == "analyze" || args[0] == "audition" || args[0] == "build") {
        const int rc = run_drum_kit_extract(args, cancel);
        return rc == 2 ? usage() : rc;
    }
    return usage();
}

}  // namespace sonora::analyze::app

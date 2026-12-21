// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze finisher-learn --manifest M.json --out learn.json
//                               [--profiles profiles_track.json] [--stems-root DIR]
//                               [--start-s N --end-s N]
//                                                   (plan finisher.role_rack, L1)
//
// Learn as a tool step: the role stems mix.render_subset produced, listed in
// the manifest (finisher_learn_tool.h), measured against each role profile's
// stored target. learn.json names the six learn_* values per insert and the
// `before` values the manifest gave, for a revert. It never writes to a
// session or an engine, reads stems only under --stems-root (default: the
// manifest's directory; no absolute path, no `..`), and refuses to overwrite an existing --out. Classic,
// Master and role-less entries are refused whole (nothing is written).
// Exit: 0 written, 1 refused or failed, 2 usage, 130 cancelled.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "commands.h"
#include "measure_cli.h"
#include "sonora/analyze/finisher_learn_tool.h"
#include "sonora/finisher/modern/seed.h"

namespace sonora::analyze::app {

namespace {

constexpr const char* kUsage =
    "sonora-analyze finisher-learn --manifest M.json --out learn.json "
    "[--profiles profiles_track.json] [--stems-root DIR] [--start-s N --end-s N]";

class FileStems final : public StemLoader {
public:
    bool load(const std::string& path, StemAudio& out, std::string& error) override {
        LoadedAudio a;
        if (!load_audio(path, a, error)) return false;
        out.samples = std::move(a.samples);
        out.channels = a.view.channels;
        out.sample_rate = a.view.sample_rate;
        return true;
    }
};

bool read_text(const std::string& path, std::string& out, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot read " + path;
        return false;
    }
    std::ostringstream s;
    s << f.rdbuf();
    out = s.str();
    return true;
}

bool number_arg(const std::string& v, double& out) {
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return !v.empty() && *end == '\0';
}

struct Options {
    std::string manifest, out, profiles;
    LearnToolOptions tool;
    bool has_start = false, has_end = false;
};

bool parse(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (i + 1 >= args.size() || a.rfind("--", 0) != 0) return why = "unexpected " + a, false;
        const std::string& v = args[++i];
        if (a == "--manifest") o.manifest = v;
        else if (a == "--out") o.out = v;
        else if (a == "--profiles") o.profiles = v;
        else if (a == "--stems-root") o.tool.stems_root = v;
        else if (a == "--start-s") {
            if (!number_arg(v, o.tool.start_s)) return why = "--start-s wants a number", false;
            o.has_start = true;
        } else if (a == "--end-s") {
            if (!number_arg(v, o.tool.end_s)) return why = "--end-s wants a number", false;
            o.has_end = true;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.manifest.empty() || o.out.empty()) return why = "--manifest and --out are required", false;
    if (o.has_start != o.has_end) return why = "--start-s and --end-s go together", false;
    o.tool.has_section = o.has_start;
    return true;
}

bool load_roles(const std::string& file, std::vector<finisher::modern::SeedProfile>& out,
                std::string& error) {
    if (file.empty()) {
        out = finisher::modern::seed_entries(finisher::Variant::Track);
        return !out.empty() || (error = "the built-in role profiles are missing", false);
    }
    std::string text;
    return read_text(file, text, error) && finisher::modern::parse_seed(text, out, error);
}

int refuse(const std::string& why) {
    std::fprintf(stderr, "sonora-analyze: finisher-learn: %s\n", why.c_str());
    return 1;
}

}  // namespace

int run_finisher_learn_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string error, text, json;
    if (!parse(args, o, error)) return usage_error(kUsage, error);
    if (cancel.load()) return 130;
    if (o.tool.stems_root.empty()) {
        const std::string parent = std::filesystem::path(o.manifest).parent_path().string();
        o.tool.stems_root = parent.empty() ? "." : parent;
    }
    std::vector<LearnManifestEntry> manifest;
    std::vector<finisher::modern::SeedProfile> roles;
    FileStems stems;
    if (!read_text(o.manifest, text, error) || !parse_learn_manifest(text, manifest, error) ||
        !load_roles(o.profiles, roles, error) || !run_finisher_learn(manifest, roles, stems, o.tool, json, error))
        return refuse(error);
    if (cancel.load()) return 130;
    if (!write_new_file(o.out, json + "\n", error)) return refuse(error);
    return 0;
}

}  // namespace sonora::analyze::app

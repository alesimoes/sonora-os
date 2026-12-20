// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze role-profile --role ID --raw R --finished F --mix M
//                             [--section t0:t1[,..]] [--path NAME=FILE]...
//                                                   (plan finisher.role_rack, A1)
//
// What the finished strip did to the raw one, against the full mix, as a
// role_profile report on stdout (the recipe's `adapt` and `reference` blocks
// are written from it). `--path NAME=FILE` names a parallel path and the
// finished strip rendered without it: the stem's LUFS drop gives the path
// its priority. All files share one sample rate and the same --section.
// Exit: 0 report written, 1 failed, 2 usage, 130 cancelled.
#include <cstdio>

#include "commands.h"
#include "measure_cli.h"
#include "sonora/analyze/measure/mix_role_profiler.h"

namespace sonora::analyze::app {

namespace {

constexpr const char* kUsage =
    "sonora-analyze role-profile --role ID --raw R --finished F --mix M "
    "[--section t0:t1[,t0:t1...]] [--path NAME=FILE]...";

struct Options {
    std::string role, raw, finished, mix, sections;
    std::vector<std::pair<std::string, std::string>> paths;   // name, file
};

bool parse(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (i + 1 >= args.size() || a.rfind("--", 0) != 0) return why = "unexpected " + a, false;
        const std::string& v = args[++i];
        if (a == "--role") o.role = v;
        else if (a == "--raw") o.raw = v;
        else if (a == "--finished") o.finished = v;
        else if (a == "--mix") o.mix = v;
        else if (a == "--section") o.sections = v;
        else if (a == "--path") {
            const std::size_t eq = v.find('=');
            if (eq == std::string::npos || eq == 0 || eq + 1 == v.size())
                return why = "--path wants NAME=FILE", false;
            o.paths.emplace_back(v.substr(0, eq), v.substr(eq + 1));
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.role.empty() || o.raw.empty() || o.finished.empty() || o.mix.empty())
        return why = "--role, --raw, --finished and --mix are required", false;
    return true;
}

}  // namespace

int run_role_profile_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string error;
    if (!parse(args, o, error)) return usage_error(kUsage, error);
    std::vector<measure::Section> sections;
    if (!o.sections.empty() && !parse_sections(o.sections, sections, error))
        return usage_error(kUsage, error);
    if (cancel.load()) return 130;

    LoadedAudio raw, finished, mix;
    std::vector<LoadedAudio> without(o.paths.size());
    const auto load = [&](const std::string& file, LoadedAudio& into) {
        if (load_audio(file, into, error)) return true;
        std::fprintf(stderr, "sonora-analyze: role-profile: %s: %s\n", file.c_str(), error.c_str());
        return false;
    };
    if (!load(o.raw, raw) || !load(o.finished, finished) || !load(o.mix, mix)) return 1;
    for (std::size_t i = 0; i < o.paths.size(); ++i)
        if (!load(o.paths[i].second, without[i])) return 1;

    measure::RoleProfileRequest rq;
    rq.role = o.role;
    rq.raw = request_of(raw, label_of(o.raw), sections);
    rq.finished = request_of(finished, label_of(o.finished), sections);
    rq.mix = request_of(mix, label_of(o.mix), sections);
    std::vector<measure::PathProbe> probes;
    for (std::size_t i = 0; i < o.paths.size(); ++i)
        probes.push_back({o.paths[i].first, request_of(without[i], label_of(o.paths[i].second), sections)});

    measure::MeasureReport report;
    measure::MixRoleProfiler profiler;
    if (!profiler.profile_with_paths(rq, probes, report, error)) {
        std::fprintf(stderr, "sonora-analyze: role-profile: %s\n", error.c_str());
        return 1;
    }
    return print_report(report);
}

}  // namespace sonora::analyze::app

// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze models --licences [--distributable] [--manifest P]
//     [--local-manifest P] [--models-dir D] [--out report.json]
// (ADR-0328 §5): lists every manifest entry whose weights are not `cleared`,
// with its licence, its card and whether the file is installed here. This is
// the audit the owner runs before the image or the source leaves their hands
// (plan ai.neural_models, risk "NC weights"): `--distributable` exits 1 when
// any `non_commercial` entry is present, so a build script can refuse.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#include "commands.h"
#include "manifest_args.h"
#include "sonora/json/json.h"

namespace sonora::analyze::app {
namespace fs = std::filesystem;
namespace {

struct Options {
    bool licences = false;
    bool distributable = false;
    std::string report;
    ManifestArgs paths;
};

int models_usage() {
    std::fputs("usage: sonora-analyze models --licences [--distributable] [--manifest P]\n"
               "       [--local-manifest P] [--models-dir D] [--out report.json]\n",
               stderr);
    return 2;
}

bool parse_args(const std::vector<std::string>& args, Options& o) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--licences") { o.licences = true; continue; }
        if (a == "--distributable") { o.distributable = true; continue; }
        if (i + 1 >= args.size()) return false;
        const std::string& v = args[++i];
        if (a == "--out") o.report = v;
        else if (a == "--manifest") o.paths.manifest = v;
        else if (a == "--local-manifest") o.paths.local_manifest = v;
        else if (a == "--models-dir") o.paths.models_dir = v;
        else return false;
    }
    return o.licences;
}

json::Value entry_json(const ManifestEntry& e, const std::string& models_dir) {
    using json::Value;
    std::error_code ec;
    Value v = Value::object();
    v.set("name", Value::string(e.name));
    v.set("weights_status", Value::string(weights_status_name(e.weights_status)));
    v.set("licence", Value::string(e.licence));
    v.set("licence_url", Value::string(e.licence_url));
    v.set("training_data_note", Value::string(e.training_data_note));
    v.set("card", Value::string(e.card));
    v.set("installed", Value::boolean(fs::exists(fs::path(models_dir) / e.file, ec)));
    return v;
}

}  // namespace

int run_models_command(const std::vector<std::string>& args, const std::atomic<bool>&) {
    Options o;
    if (!parse_args(args, o)) return models_usage();
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    resolve_manifest_args(o.paths, ec ? std::string() : exe.parent_path().string());

    std::string error;
    Manifest manifest;
    if (!load_manifests(o.paths, manifest, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    using json::Value;
    Value entries = Value::array();
    int nc = 0;
    for (const ManifestEntry& e : manifest.models) {
        if (e.weights_status == WeightsStatus::cleared) continue;
        if (e.weights_status == WeightsStatus::non_commercial) ++nc;
        entries.push(entry_json(e, o.paths.models_dir));
    }
    Value report = Value::object();
    report.set("pass", Value::string("models-licences"));
    report.set("entries", std::move(entries));
    report.set("non_commercial_count", Value::integer(nc));
    // The trigger of the plan's risk table: true means nothing here blocks a distribution.
    report.set("distributable", Value::boolean(nc == 0));

    std::string text;
    if (!json::write(report, text, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    if (o.report.empty()) {
        std::cout << text;
    } else {
        std::ofstream f(o.report, std::ios::binary);
        f << text;
        if (!f) {
            std::fprintf(stderr, "sonora-analyze: cannot write %s\n", o.report.c_str());
            return 1;
        }
    }
    if (o.distributable && nc > 0) {
        std::fprintf(stderr, "sonora-analyze: %d non_commercial model(s) in the manifest: not distributable\n", nc);
        return 1;
    }
    return 0;
}

}  // namespace sonora::analyze::app

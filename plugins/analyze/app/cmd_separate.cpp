// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze separate <wav> --out-dir DIR [--out report.json]
//     [--method auto|model|hpss] [--model NAME] [--manifest P]
//     [--local-manifest P] [--models-dir D] [--cards-root D]
//     [--allow-non-commercial-models] [--allow-conditional-models]
// (ADR-0328, plan ai.neural_models G2). Splits one file into stem WAVs, offline.
// A model runs only when it is installed on this machine, passes the manifest's
// size and sha256, and the policy allows its weights status; otherwise `auto`
// uses the classical HPSS and the report says which path ran and why. The
// stems are new files: an existing one is never overwritten.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "commands.h"
#include "manifest_args.h"
#include "separation_report.h"
#include "sonora/analyze/separation.h"
#include "sonora/json/json.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"

namespace sonora::analyze::app {
namespace fs = std::filesystem;
namespace {

struct Options {
    std::string input, out_dir, report;
    SeparationMethod method = SeparationMethod::automatic;
    std::string model;
    ManifestArgs paths;
    ModelPolicy policy;
};

int separate_usage() {
    std::fputs("usage: sonora-analyze separate <wav> --out-dir DIR [--out report.json]\n"
               "       [--method auto|model|hpss] [--model NAME] [--manifest P] [--local-manifest P]\n"
               "       [--models-dir D] [--cards-root D] [--allow-non-commercial-models]\n"
               "       [--allow-conditional-models]\n",
               stderr);
    return 2;
}

bool parse_method(const std::string& v, SeparationMethod& m) {
    if (v == "auto") m = SeparationMethod::automatic;
    else if (v == "model") m = SeparationMethod::model;
    else if (v == "hpss") m = SeparationMethod::hpss;
    else return false;
    return true;
}

bool parse_args(const std::vector<std::string>& args, Options& o) {
    if (args.empty() || args[0].rfind("--", 0) == 0) return false;
    o.input = args[0];
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--allow-non-commercial-models") { o.policy.allow_non_commercial_models = true; continue; }
        if (a == "--allow-conditional-models") { o.policy.allow_conditional_models = true; continue; }
        if (i + 1 >= args.size()) return false;
        const std::string& v = args[++i];
        if (a == "--out-dir") o.out_dir = v;
        else if (a == "--out") o.report = v;
        else if (a == "--method") { if (!parse_method(v, o.method)) return false; }
        else if (a == "--model") o.model = v;
        else if (a == "--manifest") o.paths.manifest = v;
        else if (a == "--local-manifest") o.paths.local_manifest = v;
        else if (a == "--models-dir") o.paths.models_dir = v;
        else if (a == "--cards-root") o.paths.cards_root = v;
        else return false;
    }
    return !o.out_dir.empty();
}

std::string exe_directory() {
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : exe.parent_path().string();
}

bool read_wav(const std::string& path, std::vector<float>& samples, SeparationInput& in, std::string& error) {
    WavReader r;
    if (!r.open(path, error)) return false;
    if (r.channels() < 1 || r.channels() > 2) {
        error = "separation needs a mono or stereo file, this has " + std::to_string(r.channels()) + " channels";
        return false;
    }
    if (r.frames() <= 0) {
        error = "the file has no audio";
        return false;
    }
    samples.resize(static_cast<std::size_t>(r.frames()) * r.channels());
    if (r.read(0, r.frames(), samples.data()) != r.frames()) {
        error = "read error";
        return false;
    }
    in.interleaved = samples.data();
    in.channels = r.channels();
    in.frames = r.frames();
    in.sample_rate = r.sample_rate();
    return true;
}

// New files only; whatever this run created is removed if it fails halfway.
bool write_stems(const SeparationOutput& out, const std::string& dir, const std::string& base,
                 std::vector<std::string>& files, std::string& error) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        error = dir + ": " + ec.message();
        return false;
    }
    auto undo = [&] {
        for (const std::string& f : files) fs::remove(f, ec);
        files.clear();
    };
    for (const SeparatedStem& s : out.stems) {
        const std::string path = (fs::path(dir) / (base + "." + s.name + ".wav")).string();
        WavWriter w;
        if (!w.open(path, static_cast<std::uint32_t>(out.sample_rate), static_cast<std::uint16_t>(out.channels),
                    WavWriter::Format::Float32, 0)) {
            error = path + ": cannot create (an existing file is never overwritten)";
            undo();
            return false;
        }
        files.push_back(path);
        if (!w.write(s.samples.data(), static_cast<std::size_t>(out.frames)) || !w.close()) {
            error = path + ": write failed";
            undo();
            return false;
        }
    }
    return true;
}

bool emit_report(const json::Value& report, const std::string& path, std::string& error) {
    std::string text;
    if (!json::write(report, text, error)) return false;
    if (path.empty()) {
        std::cout << text;
        return true;
    }
    std::ofstream f(path, std::ios::binary);
    f << text;
    if (!f) {
        error = "cannot write " + path;
        return false;
    }
    return true;
}

// The manifest is read for `auto` and `model`; an unreadable one in `auto`
// means "no model", with the cause kept for the report.
bool prepare_manifest(const Options& o, Manifest& m, std::string& error, std::string& unavailable) {
    if (o.method == SeparationMethod::hpss) return true;
    if (load_manifests(o.paths, m, error)) return true;
    if (o.method == SeparationMethod::automatic && o.model.empty()) {
        unavailable = error;
        error.clear();
        return true;
    }
    return false;
}

}  // namespace

int run_separate_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    if (!parse_args(args, o)) return separate_usage();
    resolve_manifest_args(o.paths, exe_directory());

    std::string error, unavailable;
    Manifest manifest;
    if (!prepare_manifest(o, manifest, error, unavailable)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    std::vector<float> samples;
    SeparationInput in;
    if (!read_wav(o.input, samples, in, error)) {
        std::fprintf(stderr, "sonora-analyze: %s: %s\n", o.input.c_str(), error.c_str());
        return 1;
    }

    SeparationSelect sel;
    sel.method = o.method;
    sel.model_name = o.model;
    sel.models_dir = o.paths.models_dir;
    sel.cards_root = o.paths.cards_root;
    sel.policy = o.policy;
    sel.onnx_built = onnx_runtime_built();
    FsFileDigest digest(kMaxNonCommercialModelBytes);
    const std::unique_ptr<RunnerFactory> factory = make_runner_factory();
    SeparationChoice choice;
    if (!choose_separation(manifest, sel, digest, *factory, choice, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    if (!unavailable.empty()) choice.fallback_reason = unavailable;
    if (!choice.fallback_reason.empty())
        std::fprintf(stderr, "sonora-analyze: separate: no model used, classical hpss instead: %s\n",
                     choice.fallback_reason.c_str());
    if (choice.backend->non_commercial())
        std::fprintf(stderr, "sonora-analyze: %s: %s (%s)\n", kNcModelLabel, choice.backend->model_name().c_str(),
                     kNcCardLabel);

    RunOptions run;
    run.cancel = &cancel;
    SeparationOutput out;
    if (!choice.backend->separate(in, run, out, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return error == "cancelled" ? 130 : 1;
    }
    std::vector<std::string> files;
    const std::string base = fs::path(o.input).stem().string();
    if (!write_stems(out, o.out_dir, base, files, error) ||
        !emit_report(make_separation_report(choice, out, files), o.report, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    return 0;
}

}  // namespace sonora::analyze::app

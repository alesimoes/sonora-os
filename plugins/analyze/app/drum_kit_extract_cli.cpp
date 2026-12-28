// SPDX-License-Identifier: GPL-3.0-or-later
//
// analyze takes --separate auto|model|none (auto: a model when one is
// installed, for a full mix; never the classical HPSS, which strips a kick's
// body), --model NAME, --piece-model NAME (a drum-piece separator the user
// installed) and the model manifest options of `separate`.
#include "drum_kit_extract_cli.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

#include "analyze.h"
#include "build.h"
#include "kit_audio.h"
#include "manifest_args.h"
#include "separation_select.h"
#include "sonora/drumkit/hit_doc.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/drumkit/kit_library.h"

namespace sonora::analyze::app {
namespace {

namespace fs = std::filesystem;
using namespace sonora::analyze::drumkit_extract;

struct Args {
    std::string input;
    std::map<std::string, std::string> value;
    ModelPolicy policy;
    bool save = false, replace = false;

    std::string get(const char* key) const {
        const auto it = value.find(key);
        return it == value.end() ? std::string() : it->second;
    }
};

bool parse(const std::vector<std::string>& args, Args& a) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& k = args[i];
        if (k == "--save") a.save = true;
        else if (k == "--replace") a.replace = true;
        else if (k == "--allow-non-commercial-models") a.policy.allow_non_commercial_models = true;
        else if (k == "--allow-conditional-models") a.policy.allow_conditional_models = true;
        else if (k.rfind("--", 0) == 0) {
            if (i + 1 >= args.size()) return false;
            a.value[k] = args[++i];
        } else if (a.input.empty()) a.input = k;
        else return false;
    }
    return true;
}

int fail(const char* verb, const std::string& why) {
    std::fprintf(stderr, "sonora-analyze: drum-kit %s: %s\n", verb, why.c_str());
    return why == "cancelled" ? 130 : 1;
}

bool parse_kind(const std::string& v, drumkit::SourceKind& k) {
    if (v == "mix") k = drumkit::SourceKind::Mix;
    else if (v == "drums") k = drumkit::SourceKind::Drums;
    else if (v == "kick") k = drumkit::SourceKind::Kick;
    else if (v == "snare") k = drumkit::SourceKind::Snare;
    else return false;
    return true;
}

bool parse_region(const std::string& v, double& start, double& end) {
    if (v.empty()) return true;
    const std::size_t colon = v.find(':');
    if (colon == std::string::npos) return false;
    char* stop = nullptr;
    const std::string s = v.substr(0, colon), e = v.substr(colon + 1);
    start = std::strtod(s.c_str(), &stop);
    if (s.empty() || *stop != '\0') return false;
    end = std::strtod(e.c_str(), &stop);
    return !e.empty() && *stop == '\0' && start >= 0.0 && end > start;
}

// A separator on this machine. `name` empty: the default one.
std::unique_ptr<SeparationBackend> installed_model(const Args& a, const std::string& name, std::string& why) {
    ManifestArgs paths;
    paths.manifest = a.get("--manifest");
    paths.local_manifest = a.get("--local-manifest");
    paths.models_dir = a.get("--models-dir");
    paths.cards_root = a.get("--cards-root");
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    resolve_manifest_args(paths, ec ? std::string() : exe.parent_path().string());
    Manifest manifest;
    if (!load_manifests(paths, manifest, why)) return nullptr;
    SeparationSelect sel;
    sel.method = SeparationMethod::model;
    sel.model_name = name;
    sel.models_dir = paths.models_dir;
    sel.cards_root = paths.cards_root;
    sel.policy = a.policy;
    sel.onnx_built = onnx_runtime_built();
    FsFileDigest digest(kMaxNonCommercialModelBytes);
    const std::unique_ptr<RunnerFactory> factory = make_runner_factory();
    SeparationChoice choice;
    if (!choose_separation(manifest, sel, digest, *factory, choice, why)) return nullptr;
    return std::move(choice.backend);
}

int run_analyze(const Args& a, const std::atomic<bool>& cancel) {
    AnalyzeRequest req;
    req.path = a.input;
    req.work_dir = a.get("--work");
    const std::string out = a.get("--out");
    const std::string mode = a.get("--separate").empty() ? "auto" : a.get("--separate");
    if (req.path.empty() || req.work_dir.empty() || out.empty() || !parse_kind(a.get("--kind"), req.kind) ||
        !parse_region(a.get("--region"), req.start_s, req.end_s) ||
        (mode != "auto" && mode != "model" && mode != "none"))
        return 2;

    std::string error;
    std::unique_ptr<SeparationBackend> separator, piece_backend;
    std::unique_ptr<BackendPieceSeparator> pieces;
    if (req.kind == drumkit::SourceKind::Mix && mode != "none") {
        separator = installed_model(a, a.get("--model"), error);
        if (!separator && (mode == "model" || !a.get("--model").empty())) return fail("analyze", error);
        if (!separator)
            std::fprintf(stderr, "sonora-analyze: drum-kit analyze: no separator, cutting from the mix: %s\n",
                         error.c_str());
    }
    if (!a.get("--piece-model").empty()) {
        piece_backend = installed_model(a, a.get("--piece-model"), error);
        if (!piece_backend) return fail("analyze", error);
        pieces = std::make_unique<BackendPieceSeparator>(*piece_backend);
    }
    req.separator = separator.get();
    req.pieces = pieces.get();
    req.cancel = &cancel;
    req.progress = [](const char* phase) { std::fprintf(stderr, "sonora-analyze: drum-kit analyze: %s\n", phase); };

    drumkit::HitDoc doc;
    std::string text;
    if (!analyze_file(req, doc, error) || !drumkit::hit_doc_to_json(doc, text, error)) return fail("analyze", error);
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    f << text;
    f.close();
    return f ? 0 : fail("analyze", out + ": cannot write");
}

bool read_doc(const std::string& path, drumkit::HitDoc& doc, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream text;
    text << f.rdbuf();
    if (!f) {
        error = path + ": cannot read";
        return false;
    }
    return drumkit::hit_doc_from_json(text.str(), doc, error);
}

int run_audition(const Args& a) {
    const std::string hits = a.get("--hits"), id = a.get("--id"), out = a.get("--out");
    if (hits.empty() || id.empty() || out.empty()) return 2;
    drumkit::HitDoc doc;
    drumkit::Sample sample;
    std::string error;
    if (!read_doc(hits, doc, error) || !render_audition(doc, id, sample, error)) return fail("audition", error);
    std::error_code ec;
    if (fs::equivalent(out, doc.source.path, ec)) return fail("audition", "--out is the source file");
    if (!write_audio(out, drumkit::kKitRate, 1, sample.audio, error)) return fail("audition", error);
    return 0;
}

int run_build(const Args& a) {
    const std::string hits = a.get("--hits"), name = a.get("--name");
    std::string path = a.get("--out");
    if (hits.empty() || name.empty() || a.save != path.empty() || (a.replace && !a.save)) return 2;
    drumkit::HitDoc doc;
    drumkit::DrumKit kit;
    std::string error;
    if (!read_doc(hits, doc, error) || !build_kit(doc, name, kit, error)) return fail("build", error);
    bool ok = false;
    if (a.save) {
        bool taken = false;
        ok = drumkit::save_kit(drumkit::system_kit_folders(), kit, a.replace, path, taken, error);
        if (taken) error += " (--replace overwrites it)";
    } else {
        ok = drumkit::write_kit(path, kit, error);
    }
    if (!ok) return fail("build", error);
    std::printf("%s\n", path.c_str());
    return 0;
}

}  // namespace

int run_drum_kit_extract(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Args a;
    if (!parse(args, a)) return 2;
    if (args[0] == "analyze") return run_analyze(a, cancel);
    return args[0] == "audition" ? run_audition(a) : run_build(a);
}

}  // namespace sonora::analyze::app

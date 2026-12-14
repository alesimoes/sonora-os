// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze reference-fx <wav> [--out report.json] [--roles a,b,...]
//     [--tempo BPM] [--seed N] [--renders N] [--dry ROLE=FILE]...
//     [--method auto|model|hpss] [--model NAME] [--manifest P]
//     [--local-manifest P] [--models-dir D] [--cards-root D]
//     [--allow-non-commercial-models] [--allow-conditional-models]
// (ADR-0339, plan ai.reference_fx_analysis PR-1). Separates one reference
// mix, measures each stem's width, reverb and modulation with classical DSP,
// fits our reverb, chorus and imager to those measurements by analysis by
// synthesis, and writes the `sonora.refx/1` report: numbers and settings, no
// audio, no path (the reference is named by its sha256 only; ADR-0339
// privacy). Without a model the classical split runs and no row claims more
// than Approximate. Offline; the search is seeded, so the same file and seed
// give the same report (only `search.time_s` reads the clock).
//
// Exit: 0 report written (rows Not reached included: an honest result), 1
// failed (unreadable file, a separation that fails), 2 usage, 130 cancelled
// (ADR-0046). The report goes to --out, else to stdout; progress to stderr.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "commands.h"
#include "model_loader.h"
#include "refx_descriptors.h"
#include "refx_leak.h"
#include "refx_renderer.h"
#include "refx_search.h"
#include "separation_select.h"
#include "manifest_args.h"
#include "sonora/analyze/refx_lossy_policy.h"
#include "sonora/analyze/refx_report_json.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/sha256.h"
#include "sonora/audio_file_reader.h"

namespace sonora::analyze::app {
namespace fs = std::filesystem;
namespace {

constexpr double kMaxReferenceS = 600.0;  // bounds memory: 10 min stereo float is 230 MB, times the stems

struct Options {
    std::string input, out;
    std::vector<RefxRole> roles;
    std::vector<std::pair<RefxRole, std::string>> dry;
    double tempo = 0.0;
    bool no_clock = false;
    int renders = 0;  // 0 = the default budget (400, or 60 under SONORA_DSP_QUICK)
    long long seed = kRefxSeed;
    SeparationMethod method = SeparationMethod::automatic;
    std::string model;
    ManifestArgs paths;
    ModelPolicy policy;
    // ADR-0350: set by the UI for a downloaded reference; graded under lossy_v1.
    std::optional<RefxSource> source;
};

int usage() {
    std::fputs("usage: sonora-analyze reference-fx <wav> [--out report.json] [--roles a,b,...]\n"
               "       [--tempo BPM] [--seed N] [--renders N] [--dry ROLE=FILE]... [--method auto|model|hpss]\n"
               "       [--model NAME] [--manifest P] [--local-manifest P] [--models-dir D] [--cards-root D]\n"
               "       [--allow-non-commercial-models] [--allow-conditional-models] [--no-clock]\n"
               "       [--source-kind local|online_lossy] [--codec-class lossless|lossy|unknown]\n",
               stderr);
    return 2;
}

bool parse_roles(const std::string& v, std::vector<RefxRole>& out) {
    std::size_t at = 0;
    while (at <= v.size()) {
        const std::size_t comma = v.find(',', at);
        const std::string name = v.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        RefxRole r;
        if (!parse_refx_role(name, r)) return false;
        out.push_back(r);
        if (comma == std::string::npos) break;
        at = comma + 1;
    }
    return true;
}

bool parse_dry(const std::string& v, Options& o) {
    const std::size_t eq = v.find('=');
    RefxRole r;
    if (eq == std::string::npos || eq + 1 >= v.size() || !parse_refx_role(v.substr(0, eq), r)) return false;
    o.dry.push_back({r, v.substr(eq + 1)});
    return true;
}

bool parse_number(const std::string& v, double& out) {
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return !v.empty() && *end == '\0' && out >= 0.0;
}

bool parse_method(const std::string& v, SeparationMethod& m) {
    if (v == "auto") m = SeparationMethod::automatic;
    else if (v == "model") m = SeparationMethod::model;
    else if (v == "hpss") m = SeparationMethod::hpss;
    else return false;
    return true;
}

RefxSource& source_of(Options& o) {
    if (!o.source) o.source = RefxSource{};
    return *o.source;
}

// One `--name value` option; false when the name or the value is not valid.
bool parse_valued(const std::string& a, const std::string& v, Options& o) {
    double d = 0.0;
    if (a == "--out") o.out = v;
    else if (a == "--roles") return parse_roles(v, o.roles);
    else if (a == "--dry") return parse_dry(v, o);
    else if (a == "--tempo") { if (!parse_number(v, d)) return false; o.tempo = d; }
    else if (a == "--seed") { if (!parse_number(v, d)) return false; o.seed = static_cast<long long>(d); }
    else if (a == "--renders") { if (!parse_number(v, d) || d < 1.0) return false; o.renders = static_cast<int>(d); }
    else if (a == "--method") return parse_method(v, o.method);
    else if (a == "--model") o.model = v;
    else if (a == "--manifest") o.paths.manifest = v;
    else if (a == "--local-manifest") o.paths.local_manifest = v;
    else if (a == "--models-dir") o.paths.models_dir = v;
    else if (a == "--cards-root") o.paths.cards_root = v;
    else if (a == "--source-kind") return parse_refx_source_kind(v, source_of(o).kind);
    else if (a == "--codec-class") return parse_refx_codec_class(v, source_of(o).codec_class);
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
        if (a == "--no-clock") { o.no_clock = true; continue; }
        if (i + 1 >= args.size() || !parse_valued(a, args[i + 1], o)) return false;
        ++i;
    }
    return true;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

std::string exe_directory() {
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : exe.parent_path().string();
}

bool quick_mode() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

// The identity of the reference: the hash of its bytes, read in pieces.
bool file_sha256(const std::string& path, std::string& hex, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = path + ": cannot open";
        return false;
    }
    Sha256 h;
    std::vector<char> buf(1 << 16);
    while (f.read(buf.data(), std::streamsize(buf.size())) || f.gcount() > 0) h.update(buf.data(), std::size_t(f.gcount()));
    hex = h.hex();
    return true;
}

bool read_wav(const std::string& path, std::vector<float>& samples, int& channels, std::int64_t& frames,
              double& rate, std::string& error) {
    AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    if (r.channels() < 1 || r.channels() > 2 || r.frames() <= 0) {
        error = path + ": needs a mono or stereo file with audio";
        return false;
    }
    if (double(r.frames()) / double(r.sample_rate()) > kMaxReferenceS) {
        error = path + ": longer than " + std::to_string(int(kMaxReferenceS)) + " s";
        return false;
    }
    samples.resize(static_cast<std::size_t>(r.frames()) * r.channels());
    if (r.read(0, r.frames(), samples.data()) != r.frames()) {
        error = path + ": read error";
        return false;
    }
    channels = int(r.channels());
    frames = r.frames();
    rate = double(r.sample_rate());
    return true;
}

bool read_dry(const std::string& path, RefxStereo& out, std::string& error) {
    std::vector<float> s;
    int ch = 0;
    std::int64_t frames = 0;
    if (!read_wav(path, s, ch, frames, out.sample_rate, error)) return false;
    out.left.resize(std::size_t(frames));
    out.right.resize(std::size_t(frames));
    for (std::size_t i = 0; i < std::size_t(frames); ++i) {
        out.left[i] = s[i * std::size_t(ch)];
        out.right[i] = s[i * std::size_t(ch) + (ch > 1 ? 1 : 0)];
    }
    return true;
}

// The model if one is installed and allowed, else the classical split; the
// fallback is named on stderr and `separation.model` stays empty.
bool choose_backend(const Options& o, SeparationChoice& choice, std::string& error) {
    Manifest manifest;
    std::string unavailable;
    if (o.method != SeparationMethod::hpss && !load_manifests(o.paths, manifest, error)) {
        if (o.method != SeparationMethod::automatic || !o.model.empty()) return false;
        unavailable = error;
        error.clear();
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
    if (!choose_separation(manifest, sel, digest, *factory, choice, error)) return false;
    if (!unavailable.empty()) choice.fallback_reason = unavailable;
    if (!choice.fallback_reason.empty())
        std::fprintf(stderr, "sonora-analyze: reference-fx: no model used, classical hpss instead: %s\n",
                     choice.fallback_reason.c_str());
    return true;
}

bool emit(const std::string& text, const std::string& path, std::string& error) {
    if (path.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f) {
        error = path + ": cannot write the report";
        return false;
    }
    return true;
}

}  // namespace

int run_reference_fx_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    if (!parse_args(args, o)) return usage();
    resolve_manifest_args(o.paths, exe_directory());

    std::string error;
    std::vector<float> samples;
    SeparationInput in;
    int channels = 0;
    std::int64_t frames = 0;
    double rate = 0.0;
    if (!read_wav(o.input, samples, channels, frames, rate, error)) return fail(error);
    in.interleaved = samples.data();
    in.channels = channels;
    in.frames = frames;
    in.sample_rate = rate;

    RefxInput input;
    input.audio = in;
    input.tempo_bpm = o.tempo;
    input.roles = o.roles;
    input.seed = o.seed;
    if (!file_sha256(o.input, input.sha256, error)) return fail(error);
    for (const auto& d : o.dry) {
        RefxStereo st;
        if (!read_dry(d.second, st, error)) return fail(error);
        input.dry.push_back({d.first, std::move(st)});
    }

    SeparationChoice choice;
    if (!choose_backend(o, choice, error)) return fail(error);

    RefxWidthDescriptor width;
    RefxReverbDescriptor reverb;
    RefxModulationDescriptor modulation;
    RefxEnvelopeLeakEstimator leaks;
    RefxNativeRenderer renderer;
    RefxCmaSearcher::Options so;
    so.max_renders = o.renders > 0 ? o.renders : (quick_mode() ? kSearchBudgetQuick : kRefxStemRenders);
    // --no-clock: no wall-clock stop and `time_s` 0, so a run is reproducible to the byte.
    if (!o.no_clock)
        so.clock = [] {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        };
    RefxCmaSearcher searcher(so);
    // No model: the split is rough, so no row may claim Matched.
    const bool classical = choice.backend->model_name().empty();
    RefxCappedSearcher capped(searcher, "classical separation, a rough split");
    RefxSearcher& use = classical ? static_cast<RefxSearcher&>(capped) : static_cast<RefxSearcher&>(searcher);

    ReferenceFxAnalyzer analyzer(*choice.backend, {&width, &reverb, &modulation}, nullptr, renderer, use, &leaks);
    RunOptions run;
    run.cancel = &cancel;
    run.progress = [](double f) { std::fprintf(stderr, "reference-fx: %.0f%%\n", f * 100.0); };
    RefxReport report;
    if (!analyzer.analyze(input, run, report, error)) {
        if (error == "cancelled") return 130;
        return fail(error);
    }
    // The source never names a link or a path; lossy_v1 is applied here, in
    // the report, so no reader can show lossless-grade confidence.
    report.source = o.source;
    apply_refx_lossy_policy(report);
    std::string text;
    if (!write_refx_report(report, text, error)) return fail("the report failed its own contract: " + error);
    if (!emit(text, o.out, error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::app

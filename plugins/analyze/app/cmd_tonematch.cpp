// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze tonematch <ref.wav> --region S:E --di di.wav
//                [--class guitar|kick|snare] [--isolate none|hpss|ml]
//                [--out report.json]                              (ADR-0309)
//
// Moves a chain of our own native processors (eq, saturator, amp, cab) until
// the operator's DI, played through it, measures like the reference region
// (5-30 s where the guitar is exposed). The reference is read and closed;
// only the measures are reported, labelled by its file name as given. No
// network, no name of an artist or product is held or printed. Settings
// come out, never audio (ADR-0011 §4.1).
//
// Exit: 0 report written (red verdicts included: an honest failure is a
// result), 1 failed (unreadable file, ml stem model not installed, a class
// without its profile), 2 usage, 130 cancelled (ADR-0046). The report goes
// to --out, else to stdout; progress lines go to stderr.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "capture_probe.h"
#include "chain_renderer.h"
#include "commands.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tonematch_report.h"
#include "sonora/wav_reader.h"
#include "tone_audio.h"
#include "tone_isolate.h"
#include "tone_searcher.h"
#include "warm_start_cli.h"
#include "tonematch_pipeline.h"

#ifndef SONORA_TONE_DEFAULT_CAPTURES
#define SONORA_TONE_DEFAULT_CAPTURES "plugins/native/ampcab/captures"
#endif
#ifndef SONORA_TONE_DEFAULT_CARDS
#define SONORA_TONE_DEFAULT_CARDS "brain/models"
#endif

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::tonematch;
namespace fs = std::filesystem;

constexpr double kMinDiSeconds = 2.0;
constexpr double kMaxDiSeconds = 30.0;

struct Options {
    std::string reference;
    std::string di;
    std::string out;
    double start_s = 0.0;
    double end_s = 0.0;
    bool have_region = false;
    InstrumentClass cls = InstrumentClass::Guitar;
    IsolateMode isolate = IsolateMode::Hpss;
    WarmStartChoice warm;  // --warm-start auto (default) | off | <model>
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: tonematch: %s\n", why);
    std::fputs(
        "usage: sonora-analyze tonematch <ref.wav> --region S:E --di di.wav"
        " [--class guitar|kick|snare] [--isolate none|hpss|ml]"
        " [--warm-start auto|off|<model>] [--out report.json]\n",
        stderr);
    return 2;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool parse_region(const std::string& v, Options& o) {
    const std::size_t colon = v.find(':');
    if (colon == std::string::npos) return false;
    char* end = nullptr;
    const std::string a = v.substr(0, colon), b = v.substr(colon + 1);
    o.start_s = std::strtod(a.c_str(), &end);
    if (a.empty() || *end != '\0') return false;
    o.end_s = std::strtod(b.c_str(), &end);
    if (b.empty() || *end != '\0') return false;
    o.have_region = true;
    return true;
}

// False with `why` for a malformed command line.
bool parse_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) {
            if (!o.reference.empty()) return why = "more than one reference file", false;
            o.reference = a;
            continue;
        }
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        if (a == "--region") {
            if (!parse_region(v, o)) return why = "--region wants S:E in seconds", false;
        } else if (a == "--di") {
            o.di = v;
        } else if (a == "--out") {
            o.out = v;
        } else if (a == "--class") {
            if (!parse_instrument_class(v, o.cls)) return why = "unknown class '" + v + "'", false;
        } else if (a == "--isolate") {
            if (!parse_isolate_mode(v, o.isolate)) return why = "unknown isolate mode '" + v + "'", false;
        } else if (a == "--warm-start") {
            if (!parse_warm_start_arg(v, o.warm)) return why = "--warm-start wants auto, off or a model name", false;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.reference.empty() || o.di.empty() || !o.have_region) return why = "a reference, --region and --di are required", false;
    if (!(o.start_s >= 0.0) || !(o.end_s - o.start_s >= kTonematchRegionMinS) ||
        !(o.end_s - o.start_s <= kTonematchRegionMaxS))
        return why = "the region must be 5 to 30 seconds", false;
    return true;
}

// Frames [first, first + count) of a WAV, summed to mono, at the file's rate.
bool read_mono(const std::string& path, double first_s, double last_s, MonoBuffer& out, std::string& error) {
    sonora::WavReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const double rate = double(r.sample_rate());
    const std::int64_t first = static_cast<std::int64_t>(first_s * rate);
    std::int64_t last = last_s > 0.0 ? static_cast<std::int64_t>(last_s * rate) : r.frames();
    if (first >= r.frames() || (last_s > 0.0 && last > r.frames())) {
        error = path + ": the file is shorter than the part asked for";
        return false;
    }
    last = std::min(last, r.frames());
    const std::int64_t n = last - first;
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> buf(static_cast<std::size_t>(n) * ch);
    if (r.read(first, n, buf.data()) != n) {
        error = path + ": read error";
        return false;
    }
    out.sample_rate = rate;
    out.samples.assign(static_cast<std::size_t>(n), 0.0f);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        float s = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) s += buf[i * ch + c];
        out.samples[i] = s / float(ch);
    }
    return true;
}

bool quick_mode() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

class CommandProgress final : public SearchProgress {
public:
    explicit CommandProgress(const std::atomic<bool>& cancel) : cancel_(cancel) {}
    void on_evaluation(int evaluation, int budget, double best_cost, const std::vector<FeatureResidual>&) override {
        if (evaluation % kSearchPopulation == 1 || evaluation == budget)
            std::fprintf(stderr, "tonematch: evaluation %d of %d, best cost %.2f\n", evaluation, budget, best_cost);
    }
    bool cancelled() const override { return cancel_.load(); }

private:
    const std::atomic<bool>& cancel_;
};

bool write_report(const Options& o, const std::string& text, std::string& error) {
    if (o.out.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(o.out, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = o.out + ": cannot write the report";
        return false;
    }
    return true;
}

}  // namespace

namespace sonora::analyze::app {

int run_tonematch_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());

    PipelineInput in;
    if (!instrument_profile(o.cls, in.profile, error)) return fail(error);
    // Before any file is read: a mode that cannot run must not cost the
    // operator a long analysis first (ADR-0066: no silent fallback).
    if (o.isolate == IsolateMode::Ml) {
        std::string reason;
        if (!ml_isolation_available(reason)) return fail("tonematch: " + reason);
    }

    in.reference_name = fs::path(o.reference).filename().string();
    in.region_start_s = o.start_s;
    in.region_end_s = o.end_s;
    in.isolate = o.isolate;
    in.budget = quick_mode() ? kSearchBudgetQuick : kSearchBudget;

    MonoBuffer region, di;
    if (!read_mono(o.reference, o.start_s, o.end_s, region, error) ||
        !read_mono(o.di, 0.0, 0.0, di, error))
        return fail(error);
    if (double(di.samples.size()) / di.sample_rate < kMinDiSeconds)
        return fail(o.di + ": the DI is shorter than 2 seconds");
    di.samples.resize(std::min(di.samples.size(), static_cast<std::size_t>(kMaxDiSeconds * di.sample_rate)));
    MonoBuffer region48;
    if (!resample_mono(region, kAnalysisRate, region48, error) || !isolate_guitar(region48, o.isolate, in.reference, error))
        return fail(error);
    in.di = std::move(di);
    in.captures_installed = amp_captures_installed(SONORA_TONE_DEFAULT_CAPTURES, SONORA_TONE_DEFAULT_CARDS);
    if (cancel.load()) return 130;

    // ADR-0310: off reads no manifest; auto and a named model degrade to the
    // plain search with the reason in the report.
    in.warm_mode = o.warm.mode;
    std::unique_ptr<RunnerFactory> runners;
    std::unique_ptr<ParamPredictor> predictor;
    if (o.warm.mode != WarmStartMode::Off) {
        ManifestArgs paths;
        resolve_manifest_args(paths, running_exe_directory());
        runners = make_runner_factory(1);
        predictor = make_warm_start_predictor(o.warm, in.profile, guitar_seed_chain(in.profile), paths, *runners);
        in.predictor = predictor.get();
    }

    NativeChainRenderer renderer;
    CmaToneSearcher searcher;
    CommandProgress progress(cancel);
    TonematchReport report;
    bool cancelled = false;
    if (!run_tonematch(in, renderer, searcher, progress, report, cancelled, error)) return fail(error);
    if (cancelled) return 130;
    if (report.warm_start) std::fprintf(stderr, "tonematch: %s\n", warm_start_line(report.warm_start->outcome).c_str());

    std::string text;
    if (!tonematch_report_to_json(report, text, error) || !write_report(o, text, error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::app

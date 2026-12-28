// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav
//                [--dry dry.wav] [--mode auto|capture|isolated|mix]
//                [--budget fast|best] [--good-enough on|off]
//                [--di-take ID] --session DIR [--out report.json]
//                                                       (ADR-0323, ADR-0324)
//
// Fits a neural amp model (a fixed-architecture `.nam`, run in real time by
// the Tone Match plugin) to the reference tone in three cases: a paired
// capture (wet + dry of one performance), an isolated guitar stem, or a mix.
// The ADR-0309 chain search runs first as the baseline; the trainer
// (tools/train.sh tonematch) is a separate process; the network is verified
// through the shipped C++ kernels and kept only if it scores better than the
// chain. The model and its card go to DIR/assets/tonematch/<sha256>.nam; the
// reference's audio is never stored, its name never read: only its sha256.
//
// stdout: one JSON progress line per step (sonora.tonematch.progress/1); the
// report goes to --out (else it is the last stdout line). Exit: 0 report
// written (Not reached included), 1 the pass failed (unreadable file, no
// trainer installed), 2 usage, 130 cancelled (ADR-0046).
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "capture_probe.h"
#include "chain_renderer.h"
#include "commands.h"
#include "fit_files.h"
#include "neural_fit.h"
#include "reference_prep.h"
#include "sonora/analyze/tonematch_neural.h"
#include "sonora/analyze/tonematch_report.h"
#include "tone_audio.h"
#include "tone_searcher.h"
#include "trainer_posix.h"

#ifndef SONORA_TONE_DEFAULT_CAPTURES
#define SONORA_TONE_DEFAULT_CAPTURES "plugins/native/ampcab/captures"
#endif
#ifndef SONORA_TONE_DEFAULT_CARDS
#define SONORA_TONE_DEFAULT_CARDS "brain/models"
#endif

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::neural;
namespace tm = sonora::tonematch;
namespace fs = std::filesystem;

constexpr double kMinDiSeconds = 2.0;
constexpr double kMaxDiSeconds = 30.0;

struct Options {
    std::string reference, di, dry, session, out, di_take;
    double start_s = 0.0, end_s = 0.0;
    bool have_region = false;
    bool auto_mode = true;
    tm::Mode mode = tm::Mode::Isolated;
    FitBudget budget = FitBudget::Fast;
    bool good_enough = true;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: tonematch-neural: %s\n", why);
    std::fputs(
        "usage: sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav [--dry dry.wav]"
        " [--mode auto|capture|isolated|mix] [--budget fast|best] [--good-enough on|off]"
        " --session DIR [--out report.json]\n",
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

bool parse_choice(const std::string& a, const std::string& v, Options& o, std::string& why) {
    if (a == "--mode") {
        o.auto_mode = v == "auto";
        if (!o.auto_mode && !tm::parse_mode(v, o.mode)) return why = "unknown mode '" + v + "'", false;
    } else if (a == "--budget") {
        if (v == "fast") o.budget = FitBudget::Fast;
        else if (v == "best") o.budget = FitBudget::Best;
        else return why = "unknown budget '" + v + "'", false;
    } else if (a == "--good-enough") {
        if (v != "on" && v != "off") return why = "--good-enough wants on or off", false;
        o.good_enough = v == "on";
    }
    return true;
}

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
        } else if (a == "--di") o.di = v;
        else if (a == "--dry") o.dry = v;
        else if (a == "--session") o.session = v;
        else if (a == "--out") o.out = v;
        else if (a == "--di-take") o.di_take = v;
        else if (a == "--mode" || a == "--budget" || a == "--good-enough") {
            if (!parse_choice(a, v, o, why)) return false;
        } else return why = "unknown option " + a, false;
    }
    if (o.reference.empty() || o.di.empty() || o.session.empty() || !o.have_region)
        return why = "a reference, --region, --di and --session are required", false;
    if (!(o.start_s >= 0.0) || !(o.end_s - o.start_s >= kTonematchRegionMinS) ||
        !(o.end_s - o.start_s <= kTonematchRegionMaxS))
        return why = "the region must be 5 to 30 seconds", false;
    if (!o.auto_mode && o.mode == tm::Mode::Capture && o.dry.empty()) return why = "capture mode needs --dry", false;
    if (!o.auto_mode && o.mode != tm::Mode::Capture && !o.dry.empty())
        return why = "--dry belongs to capture mode", false;
    return true;
}

// The command's test compiles this file with a shorter baseline search: it
// checks exit codes, reports and assets, not how good the baseline gets.
#ifndef SONORA_TMN_QUICK_SEARCH_BUDGET
#define SONORA_TMN_QUICK_SEARCH_BUDGET kSearchBudgetQuick
#endif

bool quick_mode() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

// Progress lines to stdout, one per line, flushed: the window reads a pipe.
class StdoutSink final : public ProgressSink {
public:
    void on_progress(const TrainerProgress& p) override {
        std::cout << format_progress_line(p) << '\n' << std::flush;
    }
};

class ScopedDir {
public:
    explicit ScopedDir(std::string p) : path_(std::move(p)) {}
    ~ScopedDir() {
        std::error_code ec;
        if (!path_.empty()) fs::remove_all(path_, ec);
    }
    ScopedDir(const ScopedDir&) = delete;
    ScopedDir& operator=(const ScopedDir&) = delete;
    const std::string& path() const { return path_; }

private:
    std::string path_;
};

// The work folder holds the isolated reference and the DI: the reference's
// audio is a temporary, gone when the command ends.
std::string make_work_dir() {
    std::error_code ec;
    std::string tmpl = (fs::temp_directory_path(ec) / "sonora-tmn-XXXXXX").string();
    if (ec || !mkdtemp(tmpl.data())) return {};
    return tmpl;
}

bool write_report(const Options& o, const std::string& text, std::string& error) {
    if (o.out.empty()) {
        std::string one = text;
        while (!one.empty() && one.back() == '\n') one.pop_back();
        std::cout << one << '\n' << std::flush;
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

std::string short_id(const std::string& sha) { return "di-" + sha.substr(0, 12); }

bool prepare_capture(const Options& o, FitInput& in, std::string& error) {
    MonoBuffer dry;
    const double margin = 1.0;
    const double first = std::max(0.0, o.start_s - margin);
    if (!read_mono_region(o.dry, first, o.end_s + margin, false, dry, error)) return false;
    MonoBuffer wet48, dry48;
    if (!tonematch::resample_mono(in.reference, tonematch::kAnalysisRate, wet48, error) ||
        !tonematch::resample_mono(dry, tonematch::kAnalysisRate, dry48, error))
        return false;
    PairAlignment al;
    const std::size_t nominal = static_cast<std::size_t>((o.start_s - first) * tonematch::kAnalysisRate);
    if (!align_pair(wet48.samples, dry48.samples, nominal, al, error)) return false;
    std::fprintf(stderr, "tonematch-neural: the dry is %.1f ms %s than its place in the region (correlation %.2f)\n",
                 std::fabs(al.offset_ms), al.offset_ms >= 0.0 ? "later" : "earlier", al.confidence);
    in.reference.sample_rate = tonematch::kAnalysisRate;
    in.reference.samples.assign(wet48.samples.begin() + static_cast<std::ptrdiff_t>(al.wet_begin),
                                wet48.samples.begin() + static_cast<std::ptrdiff_t>(al.wet_begin + al.length));
    in.di.sample_rate = tonematch::kAnalysisRate;
    in.di.samples.assign(dry48.samples.begin() + static_cast<std::ptrdiff_t>(al.dry_begin),
                         dry48.samples.begin() + static_cast<std::ptrdiff_t>(al.dry_begin + al.length));
    in.has_pair = true;
    return true;
}

bool prepare_input(const Options& o, FitInput& in, std::string& error) {
    MonoBuffer region, di;
    std::string ref_sha, di_sha;
    if (!read_mono_region(o.reference, o.start_s, o.end_s, true, region, error) ||
        !read_mono_region(o.di, 0.0, 0.0, false, di, error))
        return false;
    if (double(di.samples.size()) / di.sample_rate < kMinDiSeconds) {
        error = o.di + ": the DI is shorter than 2 seconds";
        return false;
    }
    di.samples.resize(std::min(di.samples.size(), static_cast<std::size_t>(kMaxDiSeconds * di.sample_rate)));
    if (!file_sha256(o.reference, ref_sha) || !file_sha256(o.dry.empty() ? o.di : o.dry, di_sha)) {
        error = "cannot read a file to identify it";
        return false;
    }
    in.reference_sha256 = ref_sha;
    in.di_take_id = o.di_take.empty() ? short_id(di_sha) : o.di_take;
    in.region_start_s = static_cast<float>(o.start_s);
    in.region_end_s = static_cast<float>(o.end_s);
    in.budget = o.budget;
    in.good_enough = o.good_enough;
    in.quick = quick_mode();
    in.search_budget = in.quick ? SONORA_TMN_QUICK_SEARCH_BUDGET : kSearchBudget;
    in.session_dir = o.session;
    in.di = std::move(di);

    MonoBuffer region48;
    if (!tonematch::resample_mono(region, tonematch::kAnalysisRate, region48, error)) return false;
    Dominance dom;
    in.mode = o.auto_mode ? (o.dry.empty() ? tm::Mode::Isolated : tm::Mode::Capture) : o.mode;
    if (o.auto_mode && o.dry.empty()) {
        if (!measure_dominance(region48, dom, error)) return false;
        in.mode = classify(dom);
        std::fprintf(stderr, "tonematch-neural: mode %s (sustained %.2f, low band %.3f)\n", tm::mode_name(in.mode),
                     dom.harmonic_ratio, dom.low_band_ratio);
    }
    in.reference = std::move(region48);
    if (in.mode == tm::Mode::Capture) return prepare_capture(o, in, error);
    if (in.mode == tm::Mode::Mix) {
        Isolation iso;
        if (!make_default_isolator()->isolate(in.reference, iso, error)) return false;
        if (!iso.warning.empty()) std::fprintf(stderr, "tonematch-neural: %s\n", iso.warning.c_str());
        in.reference = std::move(iso.stem);
        in.separator_id = iso.separator_id;
        in.separator_licence = iso.separator_licence;
    }
    return true;
}

}  // namespace

namespace sonora::analyze::app {

int run_tonematch_neural_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());

    // Before any file is read: a missing trainer or session must not cost the
    // operator a long analysis first (ADR-0066: no silent fallback).
    PosixTrainerRunner trainer(default_trainer_script());
    if (!trainer.available(why)) return fail("tonematch-neural: " + why);
    std::error_code ec;
    if (!fs::is_directory(o.session, ec)) return fail("tonematch-neural: " + o.session + ": the session folder does not exist");

    FitInput in;
    if (!prepare_input(o, in, error)) return fail(error);
    if (cancel.load()) return 130;
    in.captures_installed = tonematch::amp_captures_installed(SONORA_TONE_DEFAULT_CAPTURES, SONORA_TONE_DEFAULT_CARDS);

    const ScopedDir work(make_work_dir());
    if (work.path().empty()) return fail("tonematch-neural: cannot make a work folder");
    in.work_dir = work.path();

    tonematch::NativeChainRenderer renderer;
    tonematch::CmaToneSearcher searcher;
    StdoutSink sink;
    FitDeps deps{renderer, searcher, trainer, sink, cancel};
    FitOutcome out;
    const FitStatus st = run_neural_fit(in, deps, out);
    for (const std::string& n : out.notes) std::fprintf(stderr, "tonematch-neural: %s\n", n.c_str());
    if (st == FitStatus::Failed) return fail(out.error);
    if (out.has_report && !write_report(o, format_neural_report(out.report), error)) return fail(error);
    return st == FitStatus::Cancelled ? 130 : 0;
}

}  // namespace sonora::analyze::app

// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N]
//                [--destination sonora|streaming|album|broadcast|custom]
//                [--curve sonora|<ref.wav>] [--low-end curve|keep|more]
//                [--region S:E] [--quick]
//                [--out report.json]                              (ADR-0318)
//
// Diagnoses the mix (BS.1770 loudness, true peak, LRA, crest, 1/3-octave
// balance against the target curve, correlation, mono-sum loss), searches a
// chain of our own native processors for the Master (eq, multiband, imager,
// the mastering console) on an excerpt, verifies it on the whole song and
// reports what landed, what did not, and what it cost in dynamics. Settings
// and figures come out, never audio (ADR-0011 §4.1); no network; the
// reference curve file is read, measured and closed, its name echoed as
// given and never identified.
//
// --low-end: `keep` never cuts bass the mix has over the curve, `more` adds
// weight, `curve` follows the curve both ways. Default: `keep` on the Sonora
// curve, whose bass is a general figure, `curve` on a reference, whose bass is
// what the operator chose.
//
// The default target is Sonora's: -12 LUFS, -2 dBTP (not the Bounce window's -9).
// --target-lufs / --ceiling change it; figures that are not a destination's
// own make it `custom` (-30..-6 LUFS, -3..-0.1 dBTP). --quick (or
// SONORA_DSP_QUICK=1) lowers the search to 40 renders.
//
// Exit: 0 report written (red verdicts included: an honest failure is a
// result), 1 failed (unreadable file, silent or too short), 2 usage, 130
// cancelled (ADR-0046). The report goes to --out, else to stdout; progress
// lines go to stderr.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

#include "commands.h"
#include "master_analyser.h"
#include "master_curve.h"
#include "master_pipeline.h"
#include "master_renderer.h"
#include "master_searcher.h"
#include "rules_locator.h"
#include "sonora/analyze/master_report.h"
#include "sonora/audio_file_reader.h"

namespace {

using namespace sonora::analyze;
namespace fs = std::filesystem;
namespace mst = sonora::analyze::master;

struct Options {
    std::string mix;
    std::string out;
    std::string curve = "sonora";
    MasterDestination destination = MasterDestination::Sonora;
    MasterLowEnd low_end = MasterLowEnd::Keep;
    bool have_low_end = false;
    bool have_lufs = false, have_ceiling = false, have_region = false, quick = false;
    double lufs = 0.0, ceiling = 0.0;
    double start_s = 0.0, end_s = 0.0;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: master: %s\n", why);
    std::fputs(
        "usage: sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N]"
        " [--destination sonora|streaming|album|broadcast|custom] [--curve sonora|<ref.wav>]"
        " [--low-end curve|keep|more] [--region S:E] [--quick] [--out report.json]\n",
        stderr);
    return 2;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool parse_number(const std::string& v, double& out) {
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return !v.empty() && *end == '\0' && std::isfinite(out);
}

bool parse_region(const std::string& v, Options& o) {
    const std::size_t colon = v.find(':');
    if (colon == std::string::npos) return false;
    if (!parse_number(v.substr(0, colon), o.start_s) || !parse_number(v.substr(colon + 1), o.end_s)) return false;
    o.have_region = true;
    return o.start_s >= 0.0 && o.end_s > o.start_s;
}

bool parse_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--quick") {
            o.quick = true;
            continue;
        }
        if (a.rfind("--", 0) != 0) {
            if (!o.mix.empty()) return why = "more than one mix file", false;
            o.mix = a;
            continue;
        }
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        if (a == "--target-lufs") {
            if (!parse_number(v, o.lufs)) return why = "--target-lufs wants a number", false;
            o.have_lufs = true;
        } else if (a == "--ceiling") {
            if (!parse_number(v, o.ceiling)) return why = "--ceiling wants a number", false;
            o.have_ceiling = true;
        } else if (a == "--destination") {
            if (!parse_master_destination(v, o.destination)) return why = "unknown destination '" + v + "'", false;
        } else if (a == "--curve") {
            o.curve = v;
        } else if (a == "--low-end") {
            if (!parse_master_low_end(v, o.low_end)) return why = "--low-end wants curve, keep or more", false;
            o.have_low_end = true;
        } else if (a == "--region") {
            if (!parse_region(v, o)) return why = "--region wants S:E in seconds, E after S", false;
        } else if (a == "--out") {
            o.out = v;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.mix.empty()) return why = "a mix file is required", false;
    return true;
}

// The destination's row, with any figure given by hand on top; figures that
// are not the destination's own make it custom.
bool resolve_target(const Options& o, LoudnessTarget& t, std::string& why) {
    t = destination_target(o.destination);
    if (o.have_lufs) t.lufs = o.lufs;
    if (o.have_ceiling) t.ceiling_dbtp = o.ceiling;
    if (o.destination != MasterDestination::Custom && (o.have_lufs || o.have_ceiling)) {
        const LoudnessTarget preset = destination_target(o.destination);
        if (t.lufs != preset.lufs || t.ceiling_dbtp != preset.ceiling_dbtp) t.destination = MasterDestination::Custom;
    }
    return loudness_target_valid(t, why);
}

// Frames [start_s, end_s) of a WAV as two channels: a mono file is both,
// more than two keep the first pair.
bool read_stereo(const std::string& path, const Options* region, StereoBuffer& out, std::string& error) {
    sonora::AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const double rate = double(r.sample_rate());
    std::int64_t first = 0, last = r.frames();
    if (region && region->have_region) {
        first = static_cast<std::int64_t>(region->start_s * rate);
        last = static_cast<std::int64_t>(region->end_s * rate);
        if (first >= r.frames() || last > r.frames()) {
            error = path + ": the region is outside the file";
            return false;
        }
    }
    const std::int64_t n = last - first;
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> buf(static_cast<std::size_t>(n) * ch);
    if (n <= 0 || r.read(first, n, buf.data()) != n) {
        error = path + ": read error or empty region";
        return false;
    }
    out.sample_rate = rate;
    out.left.resize(static_cast<std::size_t>(n));
    out.right.resize(static_cast<std::size_t>(n));
    for (std::size_t i = 0; i < out.left.size(); ++i) {
        out.left[i] = buf[i * ch];
        out.right[i] = ch > 1 ? buf[i * ch + 1] : buf[i * ch];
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
            std::fprintf(stderr, "master: evaluation %d of %d, best cost %.2f\n", evaluation, budget, best_cost);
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

int run_master_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());
    mst::MasterRunOptions run;
    if (!resolve_target(o, run.target, why)) return usage(why.c_str());
    run.budget = (o.quick || quick_mode()) ? kMasterSearchBudgetQuick : kMasterSearchBudget;
    // ADR-0046's table is the search's second first guess. A missing table is
    // said, not fatal: the analytic guess alone still gives a chain.
    MasteringRules rules;
    std::string rules_error;
    if (load_rules(rules, rules_error))
        run.rules = &rules;
    else
        std::fprintf(stderr, "master: %s\nmaster: the search starts from the analytic first guess only\n", rules_error.c_str());

    StereoBuffer song;
    if (!read_stereo(o.mix, &o, song, error)) return fail(error);
    if (o.curve == "sonora") {
        run.curve = mst::sonora_curve();
    } else {
        StereoBuffer ref;
        if (!read_stereo(o.curve, nullptr, ref, error) ||
            !mst::reference_curve(ref, fs::path(o.curve).filename().string(), run.curve, error))
            return fail(error);
    }
    run.low_end = o.have_low_end ? o.low_end : o.curve == "sonora" ? MasterLowEnd::Keep : MasterLowEnd::Curve;
    if (cancel.load()) return 130;

    mst::NativeMasterRenderer renderer;
    mst::MasterAnalyser measurer;
    // A candidate's render takes seconds: a generation is rendered on as many
    // threads as the machine has, one per candidate at most; the report does not depend on it.
    const int workers = static_cast<int>(std::min<unsigned>(std::max(1u, std::thread::hardware_concurrency()), unsigned(mst::kMaxWorkers)));
    mst::CmaMasterSearcher searcher(
        [] { return std::unique_ptr<MasterRenderer>(new mst::NativeMasterRenderer()); },
        [] { return std::unique_ptr<MasterMeasurer>(new mst::MasterAnalyser()); }, workers);
    CommandProgress progress(cancel);
    MasterReport report;
    bool cancelled = false;
    if (!mst::run_master(song, run, renderer, measurer, searcher, progress, report, cancelled, error)) return fail(error);
    if (cancelled) return 130;

    std::string text;
    if (!master_report_to_json(report, text, error) || !write_report(o, text, error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::app

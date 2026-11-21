// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E
//                --track owner.wav [--track-region S:E] --session DIR
//                [--mode auto|isolated|mix] [--isolate none|hpss|ml]
//                [--budget fast|best] [--good-enough on|off] [--out report.json]
//                                                         (ADR-0325, ADR-0326)
//
// The native-chain baseline of Tone Match Drum: the owner's kick or snare
// track, played through gate -> eq -> transient -> compressor -> saturator ->
// eq, is moved until its averaged clean hit measures like the reference's
// (the eight families of drum_features.h). The reference is read and closed;
// only measures are reported. No network; no name of an artist or product is
// held or printed. Settings come out, never audio (ADR-0011 §4.1).
//
// Written into --session DIR/tonematch/: drum_chain.json (the proposal),
// owner_hits.json and reference_hits.json (the window's hit strip). The report
// goes to --out, else to stdout; progress lines (the neural fit's schema,
// phase baseline) go to stderr.
//
// Not in this build, refused with exit 1 and a message, never silently
// skipped: --print / --mode capture (the paired fit and ESR), --voice on
// (ADR-0327), the neural stages.
//
// Exit: 0 report written (Not reached included), 1 failed (unreadable file,
// class mismatch, too few clean hits, ml stem model not installed), 2 usage,
// 130 cancelled (ADR-0046).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "chain_renderer.h"
#include "commands.h"
#include "drum_dsp.h"
#include "drum_hits.h"
#include "drum_pipeline.h"
#include "sonora/analyze/tonematch_report.h"
#include "tone_audio.h"
#include "tone_isolate.h"
#include "tone_searcher.h"

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::tonematch;
namespace tmn = sonora::tonematch;
namespace fs = std::filesystem;

struct Options {
    std::string reference, owner, session, out;
    double ref_start = 0.0, ref_end = 0.0, own_start = 0.0, own_end = 0.0;
    bool have_region = false, have_own_region = false, have_print = false, voice = false;
    InstrumentClass cls = InstrumentClass::Guitar;
    std::string mode = "auto";
    IsolateMode isolate = IsolateMode::Hpss;
    FitBudget budget = FitBudget::Fast;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: tonematch-drum: %s\n", why);
    std::fputs(
        "usage: sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E --track owner.wav"
        " --session DIR [--track-region S:E] [--mode auto|isolated|mix] [--isolate none|hpss|ml]"
        " [--budget fast|best] [--good-enough on|off] [--out report.json]\n",
        stderr);
    return 2;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool parse_span(const std::string& v, double& a, double& b) {
    const std::size_t colon = v.find(':');
    if (colon == std::string::npos) return false;
    char* end = nullptr;
    const std::string s = v.substr(0, colon), e = v.substr(colon + 1);
    a = std::strtod(s.c_str(), &end);
    if (s.empty() || *end != '\0') return false;
    b = std::strtod(e.c_str(), &end);
    return !e.empty() && *end == '\0';
}

bool parse_value(const std::string& a, const std::string& v, Options& o, std::string& why) {
    if (a == "--region") {
        if (!parse_span(v, o.ref_start, o.ref_end)) return why = "--region wants S:E in seconds", false;
        o.have_region = true;
    } else if (a == "--track-region") {
        if (!parse_span(v, o.own_start, o.own_end)) return why = "--track-region wants S:E in seconds", false;
        o.have_own_region = true;
    } else if (a == "--track") {
        o.owner = v;
    } else if (a == "--session") {
        o.session = v;
    } else if (a == "--out") {
        o.out = v;
    } else if (a == "--print") {
        o.have_print = true;
    } else if (a == "--class") {
        if (!parse_instrument_class(v, o.cls) || o.cls == InstrumentClass::Guitar)
            return why = "--class is kick or snare", false;
    } else if (a == "--mode") {
        if (v != "auto" && v != "isolated" && v != "mix" && v != "capture") return why = "unknown mode '" + v + "'", false;
        o.mode = v;
    } else if (a == "--isolate") {
        if (!parse_isolate_mode(v, o.isolate)) return why = "unknown isolate mode '" + v + "'", false;
    } else if (a == "--voice") {
        if (v != "on" && v != "off") return why = "--voice is on or off", false;
        o.voice = v == "on";
    } else if (a == "--budget") {
        if (v != "fast" && v != "best") return why = "--budget is fast or best", false;
        o.budget = v == "best" ? FitBudget::Best : FitBudget::Fast;
    } else if (a == "--good-enough") {
        // The baseline search always stops when every row is within 30 % of
        // its tolerance (tone_searcher.h); the switch belongs to the neural fit.
        if (v != "on" && v != "off") return why = "--good-enough is on or off", false;
    } else {
        return why = "unknown option " + a, false;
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
        if (a == "--print") {  // takes a path
            if (i + 1 >= args.size()) return why = a + " needs a value", false;
            ++i;
            o.have_print = true;
            continue;
        }
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        if (!parse_value(a, args[++i], o, why)) return false;
    }
    if (o.reference.empty() || o.owner.empty() || o.session.empty() || !o.have_region || o.cls == InstrumentClass::Guitar)
        return why = "a reference, --class, --region, --track and --session are required", false;
    if (!(o.ref_start >= 0.0) || !(o.ref_end - o.ref_start >= kTonematchRegionMinS) ||
        !(o.ref_end - o.ref_start <= kTonematchRegionMaxS))
        return why = "the region must be 5 to 30 seconds", false;
    return true;
}

bool quick_mode() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

class CommandProgress final : public SearchProgress {
public:
    explicit CommandProgress(const std::atomic<bool>& cancel) : cancel_(cancel) {}
    void on_evaluation(int evaluation, int budget, double, const std::vector<FeatureResidual>& best) override {
        if (evaluation % kSearchPopulation != 1 && evaluation != budget) return;
        TrainerProgress p;
        p.phase = FitPhase::Baseline;
        p.step = evaluation;
        p.total_steps = budget;
        for (const auto& r : best) p.scores.emplace_back(r.family + "." + r.value, static_cast<float>(r.distance / r.tolerance));
        std::fprintf(stderr, "%s\n", format_progress_line(p).c_str());
    }
    bool cancelled() const override { return cancel_.load(); }

private:
    const std::atomic<bool>& cancel_;
};

bool write_file(const std::string& path, const std::string& text, std::string& error) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = path + ": cannot write";
        return false;
    }
    return true;
}

bool write_outputs(const Options& o, const drum::DrumPipelineOutput& r, std::string& error) {
    std::error_code ec;
    const fs::path dir = fs::path(o.session) / "tonematch";
    fs::create_directories(dir, ec);
    std::string chain;
    if (!sonora::json::write(chain_proposal_json(r.chain), chain, error)) return false;
    if (!write_file((dir / "drum_chain.json").string(), chain, error) ||
        !write_file((dir / "owner_hits.json").string(), format_hit_map(r.owner_hits), error) ||
        !write_file((dir / "reference_hits.json").string(), format_hit_map(r.reference_hits), error))
        return false;
    const std::string text = format_drum_report(r.report);
    TonematchDrumReport check;
    const auto refusals = parse_drum_report(text, check);
    if (text.empty() || !refusals.empty()) {
        error = "tonematch-drum: the report did not pass its own parser: " + (refusals.empty() ? "empty" : refusals[0]);
        return false;
    }
    if (o.out.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    return write_file(o.out, text, error);
}

// The refusals of what this build does not do: named, with exit 1.
const char* unsupported(const Options& o) {
    if (o.have_print || o.mode == "capture")
        return "tonematch-drum: capture (a processed print of the same hits) needs the paired fit, not in this build";
    if (o.voice) return "tonematch-drum: Voice is not in this build (ADR-0327)";
    return nullptr;
}

}  // namespace

namespace sonora::analyze::app {

int run_tonematch_drum_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());
    if (const char* u = unsupported(o)) return fail(u);
    if (o.isolate == IsolateMode::Ml) {
        std::string reason;
        if (!ml_isolation_available(reason)) return fail("tonematch-drum: drum " + reason);
    }

    MonoBuffer ref_raw, own_raw, ref48, own48;
    if (!read_wav_mono(o.reference, o.ref_start, o.ref_end, ref_raw, error) ||
        !read_wav_mono(o.owner, o.have_own_region ? o.own_start : 0.0, o.have_own_region ? o.own_end : 0.0, own_raw,
                       error) ||
        !resample_mono(ref_raw, drum::kRate, ref48, error) || !resample_mono(own_raw, drum::kRate, own48, error))
        return fail(error);
    if (cancel.load()) return 130;

    drum::DrumPipelineInput in;
    in.cls = o.cls;
    in.mode = o.mode == "mix" ? tmn::Mode::Mix
              : o.mode == "isolated" ? tmn::Mode::Isolated
                                     : (drum::looks_like_mix(ref48.samples, o.cls) ? tmn::Mode::Mix : tmn::Mode::Isolated);
    if (in.mode == tmn::Mode::Mix) {
        // HPSS separates percussion from sustained sound, not kick from snare:
        // the mode's ceiling is Approximate and the class is told apart by hit.
        if (!isolate_drums(ref48, o.isolate, in.reference, error)) return fail(error);
        in.reference_mix = std::move(ref48);
        std::fprintf(stderr, "tonematch-drum: mix: reference isolated (%s), tier at most Approximate\n",
                     isolate_mode_name(o.isolate));
    } else {
        in.reference = std::move(ref48);
    }
    in.reference_start_s = o.ref_start;
    in.owner = std::move(own48);
    in.owner_start_s = o.have_own_region ? o.own_start : 0.0;
    in.budget = quick_mode() ? kSearchBudgetQuick : (o.budget == FitBudget::Best ? kSearchBudget : kSearchBudget / 2);

    NativeChainRenderer renderer;
    CmaToneSearcher searcher;
    CommandProgress progress(cancel);
    drum::DrumPipelineOutput out;
    bool cancelled = false;
    if (!drum::run_tonematch_drum(in, renderer, searcher, progress, out, cancelled, error)) return fail("tonematch-drum: " + error);
    if (cancelled) return 130;
    if (!write_outputs(o, out, error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::app

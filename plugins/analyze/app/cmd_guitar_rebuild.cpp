// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze guitar-rebuild <ref.wav> --region S:E --bus guitar.wav
//                [--isolate none|hpss|ml] [--out proposal.json]
//                [--fine-out fine.json]                              (ADR-0379)
//
// The guitar bus is already distorted, so there is no DI to re-amp: the pass
// measures it and the reference region (5-30 s where the guitars are exposed)
// and proposes a chain of ordinary inserts: a corrective AS EQ and two
// parallel layers (Gtr Body, Gtr Presence) with their send levels, each value
// visible, checked by an offline render through the real plugins. The output
// is the JSON of sonora.guitar_rebuild/1 (settings, never audio); the
// reference is read and closed, only its measures are used.
//
// Exit: 0 proposal written (criteria that could not be met are in its notes),
// 1 failed, 2 usage, 130 cancelled. SONORA_DSP_QUICK=1 solves on a shorter
// part of the bus with fewer steps.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "commands.h"
#include "gr_fine_report.h"
#include "gr_pipeline.h"
#include "tone_isolate.h"

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;

struct Options {
    std::string reference, bus, out, fine_out;
    double start_s = 0.0, end_s = 0.0;
    bool have_region = false;
    IsolateMode isolate = IsolateMode::Hpss;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: guitar-rebuild: %s\n", why);
    std::fputs("usage: sonora-analyze guitar-rebuild <ref.wav> --region S:E --bus guitar.wav"
               " [--isolate none|hpss|ml] [--out proposal.json] [--fine-out fine.json]\n",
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
        } else if (a == "--bus") {
            o.bus = v;
        } else if (a == "--out") {
            o.out = v;
        } else if (a == "--fine-out") {
            o.fine_out = v;
        } else if (a == "--isolate") {
            if (!parse_isolate_mode(v, o.isolate)) return why = "unknown isolate mode '" + v + "'", false;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.reference.empty() || o.bus.empty() || !o.have_region) return why = "a reference, --region and --bus are required", false;
    if (!(o.start_s >= 0.0) || !(o.end_s - o.start_s >= kTonematchRegionMinS) || !(o.end_s - o.start_s <= kTonematchRegionMaxS))
        return why = "the region must be 5 to 30 seconds", false;
    return true;
}

bool quick_mode() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

bool write_out(const Options& o, const std::string& text, std::string& error) {
    if (o.out.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(o.out, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = o.out + ": cannot write the proposal";
        return false;
    }
    return true;
}

}  // namespace

namespace sonora::analyze::app {

int run_guitar_rebuild_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());
    if (o.isolate == IsolateMode::Ml) {
        std::string reason;
        if (!tonematch::ml_isolation_available(reason)) return fail("guitar-rebuild: " + reason);
    }
    const bool quick = quick_mode();
    StereoBuffer ref, bus;
    if (!read_wav_stereo(o.reference, o.start_s, o.end_s, ref, error) || !read_wav_stereo(o.bus, 0.0, 0.0, bus, error))
        return fail(error);
    keep_loudest_seconds(bus, quick ? 6.0 : 20.0);
    if (cancel.load()) return 130;

    PipelineOptions po;
    po.isolate = o.isolate;
    po.solve.iterations = quick ? 2 : 3;
    po.solve.rounds = quick ? 3 : 5;
    po.solve.cancel = &cancel;
    PipelineResult res;
    bool cancelled = false;
    if (!run_guitar_rebuild(ref, bus, po, res, cancelled, error)) return fail(error);
    if (cancelled) return 130;
    if (!api::validate_rebuild_proposal(res.proposal, error)) return fail("guitar-rebuild: " + error);
    std::fprintf(stderr, "guitar-rebuild: %d rounds, %d renders, %zu bells, residual %.2f dB (smoothed), criteria %s\n",
                 res.fine.rounds_run, res.fine.renders, res.fine.eq.bells.size(), res.fine.eq.max_smoothed_db,
                 res.criteria.met ? "met" : "not all met");
    if (!write_out(o, api::encode_rebuild_proposal(res.proposal), error)) return fail(error);
    if (!o.fine_out.empty()) {
        std::ofstream f(o.fine_out, std::ios::binary | std::ios::trunc);
        f << fine_report_to_json(res.fine, res.criteria);
        if (!f.good()) return fail(o.fine_out + ": cannot write the fine report");
    }
    return 0;
}

}  // namespace sonora::analyze::app

// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze guitar-rebuild <ref.wav> --region S:E --bus bounce.wav
//                [--session DIR] [--tolerance DB] [--phase minimum|linear]
//                [--isolate none|hpss|ml] [--out proposal.json]       (ADR-0379)
//
// The guitar bus is already distorted, so there is no DI to re-amp: the pass
// measures the bounce of the bus and the reference region (5-30 s where the
// guitars are exposed) at 1/96 octave, solves two parallel layers (Gtr Body,
// Gtr Presence) and their sends, then matches the bounce to the target with
// one per-bin filter (FFT 131072, -24..+12 dB) by a closed loop of at most 50
// passes through the real plugins. With --session the filtered bounce, the
// per-bin gain and a sidecar are written under DIR/Audio Files/ and named in
// the proposal's render; without it only the bell-chain preview is proposed.
// The output is the JSON of sonora.guitar_rebuild/2 (settings, never audio);
// the reference is read and closed, only its measures are used. The bounce
// must be at 48 kHz.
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
#include "gr_pipeline.h"
#include "gr_render_files.h"
#include "sonora/audio_file_reader.h"
#include "tone_isolate.h"

namespace fs = std::filesystem;
namespace api = sonora::api;
namespace spectral_match = sonora::spectral_match;

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;

struct Options {
    std::string reference, bus, out, session;
    double tolerance_db = api::kDefaultRebuildToleranceDb;
    spectral_match::Phase phase = spectral_match::Phase::Minimum;
    double start_s = 0.0, end_s = 0.0;
    bool have_region = false;
    IsolateMode isolate = IsolateMode::Hpss;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: guitar-rebuild: %s\n", why);
    std::fputs("usage: sonora-analyze guitar-rebuild <ref.wav> --region S:E --bus guitar.wav"
               " [--session DIR] [--tolerance DB] [--phase minimum|linear] [--isolate none|hpss|ml] [--out proposal.json]\n",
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
        } else if (a == "--session") {
            o.session = v;
        } else if (a == "--tolerance") {
            char* end = nullptr;
            o.tolerance_db = std::strtod(v.c_str(), &end);
            if (*end != '\0' || !(o.tolerance_db >= api::kMinRebuildToleranceDb && o.tolerance_db <= api::kMaxRebuildToleranceDb))
                return why = "--tolerance wants 0.25 to 6 dB", false;
        } else if (a == "--phase") {
            if (!spectral_match::parse_phase(v, o.phase)) return why = "--phase wants minimum or linear", false;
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
    {
        sonora::AudioFileReader probe;
        if (!probe.open(o.bus, error)) return fail(o.bus + ": " + error);
        if (probe.sample_rate() != 48000) return fail(o.bus + ": the bounce must be at 48 kHz (the session's rate)");
    }
    StereoBuffer ref, bus;
    if (!read_wav_stereo(o.reference, o.start_s, o.end_s, ref, error) || !read_wav_stereo(o.bus, 0.0, 0.0, bus, error))
        return fail(error);
    if (cancel.load()) return 130;

    PipelineOptions po;
    po.isolate = o.isolate;
    po.excerpt_seconds = quick ? 6.0 : 12.0;
    po.solve.iterations = quick ? 2 : 3;
    po.solve.cancel = &cancel;
    po.match.tolerance_db = o.tolerance_db;
    po.match.phase = o.phase;
    po.match.cancel = &cancel;
    PipelineResult res;
    bool cancelled = false;
    if (!run_guitar_rebuild(ref, bus, po, res, cancelled, error)) return fail(error);
    if (cancelled) return 130;
    if (!o.session.empty() &&
        !write_render(o.session, fs::path(o.bus).filename().string(), fs::path(o.reference).filename().string(), res, error))
        return fail(error);
    if (!api::validate_rebuild_proposal(res.proposal, error)) return fail("guitar-rebuild: " + error);
    std::fprintf(stderr, "guitar-rebuild: %u passes, %zu bells (preview), stop %s%s%s\n", res.proposal.predicted.iterations,
                 res.proposal.corrective_eq.size(), api::rebuild_stop_name(res.proposal.predicted.stop), res.verdict.empty() ? "" : ": ",
                 res.verdict.c_str());
    if (!write_out(o, api::encode_rebuild_proposal(res.proposal), error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::app

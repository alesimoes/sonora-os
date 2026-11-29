// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze predictor-gate <job.json> --out rows.jsonl [--warm-start auto|<model>]
//                                                   (ADR-0310 §7, plan P5)
//
// Measures a tone parameter predictor head against the search alone
// (src/predictor/predictor_gate.h): one JSON line per target and generator
// seed after a header line. The model is found as `tonematch` finds it (the
// manifest, SONORA_MODELS_LOCAL_MANIFEST, SONORA_MODELS_DIR), so what is
// measured is the path the product runs. The rows are written to a .part
// file and renamed when complete. training/predictor/gate.py runs this in
// shards and takes the decision.
//
// Exit: 0 written, 1 failed, 2 usage, 130 cancelled (ADR-0046).
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "chain_renderer.h"
#include "commands.h"
#include "predictor_gate.h"
#include "tone_searcher.h"
#include "tonematch_pipeline.h"
#include "warm_start_cli.h"

namespace {

namespace pg = sonora::analyze::predictor_gate;
namespace fs = std::filesystem;
using namespace sonora::analyze;

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: predictor-gate: %s\n", why);
    std::fputs("usage: sonora-analyze predictor-gate <job.json> --out rows.jsonl [--warm-start auto|<model>]\n", stderr);
    return 2;
}

int fail(const std::string& why) {
    std::fprintf(stderr, "sonora-analyze: predictor-gate: %s\n", why.c_str());
    return 1;
}

}  // namespace

namespace sonora::analyze::app {

int run_predictor_gate_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    std::string job_path, out_path;
    WarmStartChoice warm;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) {
            if (!job_path.empty()) return usage("one job file");
            job_path = a;
        } else if (i + 1 >= args.size()) {
            return usage((a + " wants a value").c_str());
        } else if (a == "--out") {
            out_path = args[++i];
        } else if (a == "--warm-start") {
            if (!parse_warm_start_arg(args[++i], warm) || warm.mode == WarmStartMode::Off)
                return usage("--warm-start wants auto or a model name");
        } else {
            return usage(("unknown option " + a).c_str());
        }
    }
    if (job_path.empty() || out_path.empty()) return usage("a job file and --out are required");

    std::ifstream jf(job_path, std::ios::binary);
    std::stringstream text;
    text << jf.rdbuf();
    if (!jf.good() && !jf.eof()) return fail(job_path + ": cannot read the job");
    pg::Job job;
    std::string error;
    if (!pg::parse_job(text.str(), job, error)) return fail(error);

    render_batch::Job clip_job;
    clip_job.cls = job.cls;
    clip_job.synthetic_source = job.source;
    MonoBuffer clip;
    if (!render_batch::make_clip(clip_job, clip, error)) return fail(error);

    InstrumentProfile profile;
    if (!instrument_profile(job.cls, profile, error)) return fail(error);
    ManifestArgs paths;
    resolve_manifest_args(paths, running_exe_directory());
    const std::unique_ptr<RunnerFactory> runners = make_runner_factory(1);
    const std::unique_ptr<ParamPredictor> predictor =
        make_warm_start_predictor(warm, profile, tonematch::guitar_seed_chain(profile), paths, *runners);

    const std::string part = out_path + ".part";
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    out << pg::header_line(job) << '\n';
    tonematch::NativeChainRenderer renderer;
    tonematch::CmaToneSearcher searcher;
    std::int64_t done = 0;
    const std::int64_t total = job.count * static_cast<std::int64_t>(job.rng_seeds.size());
    for (std::int64_t k = 0; k < job.count; ++k) {
        for (const std::uint64_t rng : job.rng_seeds) {
            if (cancel.load()) {
                out.close();
                std::error_code ec;
                fs::remove(part, ec);
                return 130;
            }
            pg::Row row;
            if (!pg::run_pair(job, clip, job.first + k, rng, renderer, searcher, predictor.get(), row, error)) {
                out.close();
                std::error_code ec;
                fs::remove(part, ec);
                return fail(error);
            }
            out << pg::row_line(row) << '\n';
            std::fprintf(stderr, "predictor-gate: %lld of %lld (%s)\n", static_cast<long long>(++done),
                         static_cast<long long>(total),
                         row.used ? ("warm start: " + row.model_id).c_str() : ("no warm start: " + row.reason).c_str());
        }
    }
    out.close();
    if (!out.good()) return fail(out_path + ": cannot write the rows");
    std::error_code ec;
    fs::rename(part, out_path, ec);
    if (ec) return fail(out_path + ": " + ec.message());
    return 0;
}

}  // namespace sonora::analyze::app

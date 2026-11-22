// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze render-batch <job.json> --out rows.jsonl [--count N] [--first N]
//                                                   (ADR-0310, plan P2)
//
// Offline training data for the tone parameter predictor: N chain settings
// drawn by a seeded sampler, each rendered through the native chain over one
// clip and measured with the feature set the search computes. The job names
// the class, the seed, the count and the clip (a seeded synthetic source or a
// WAV); the rows go to --out, one JSON line per pair after a header line that
// names the columns. Same job, same bytes: nothing in the file depends on
// time or the host. The data is written to a .part file and renamed when
// complete, so a cancelled run leaves no half file. Audio is never written.
//
// Source clips must be ones we may train on (ADR-0328): the datasets are
// never committed and a head trained on non-commercial audio is marked so.
//
// Exit: 0 written, 1 failed, 2 usage, 130 cancelled (ADR-0046). Progress and
// the pairs-per-second figure go to stderr.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "chain_renderer.h"
#include "commands.h"
#include "render_batch.h"
#include "tone_extractor.h"

namespace {

namespace rb = sonora::analyze::render_batch;
namespace fs = std::filesystem;

constexpr std::int64_t kProgressEvery = 25;

struct Options {
    std::string job;
    std::string out;
    std::int64_t count = 0;
    std::int64_t first = -1;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: render-batch: %s\n", why);
    std::fputs("usage: sonora-analyze render-batch <job.json> --out rows.jsonl [--count N] [--first N]\n", stderr);
    return 2;
}

bool parse_whole(const std::string& s, std::int64_t& out) {
    char* end = nullptr;
    out = std::strtoll(s.c_str(), &end, 10);
    return !s.empty() && *end == '\0';
}

bool parse_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) {
            if (!o.job.empty()) return why = "more than one job file", false;
            o.job = a;
            continue;
        }
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        if (a == "--out") {
            o.out = v;
        } else if (a == "--count") {
            if (!parse_whole(v, o.count) || o.count < 1) return why = "--count wants a positive whole number", false;
        } else if (a == "--first") {
            if (!parse_whole(v, o.first) || o.first < 0) return why = "--first wants a whole number >= 0", false;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    if (o.job.empty() || o.out.empty()) return why = "a job file and --out are required", false;
    return true;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

}  // namespace

namespace sonora::analyze::app {

int run_render_batch_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());

    std::ifstream in(o.job, std::ios::binary);
    if (!in) return fail(o.job + ": cannot read the job");
    std::stringstream text;
    text << in.rdbuf();
    rb::Job job;
    if (!rb::parse_job(text.str(), job, error)) return fail(error);
    if (o.count > 0) job.count = o.count;
    if (o.first >= 0) job.first = o.first;

    MonoBuffer clip;
    if (!rb::make_clip(job, clip, error)) return fail(error);

    const std::string part = o.out + ".part";
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    if (!f) return fail(o.out + ": cannot write");

    rb::Sink sink;
    sink.write_line = [&f](const std::string& line) {
        f << line << '\n';
        return f.good();
    };
    sink.cancelled = [&cancel] { return cancel.load(); };
    sink.progress = [](std::int64_t done, std::int64_t total) {
        if (done % kProgressEvery == 0 || done == total)
            std::fprintf(stderr, "render-batch: %lld of %lld pairs\n", static_cast<long long>(done),
                         static_cast<long long>(total));
    };

    tonematch::NativeChainRenderer renderer;
    tonematch::ToneFeatureExtractor extractor;
    rb::Stats stats;
    bool cancelled = false;
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = rb::run_batch(job, clip, renderer, extractor, sink, stats, cancelled, error);
    f.close();
    std::error_code ec;
    if (!ok || cancelled || !f.good()) {
        fs::remove(part, ec);
        return cancelled ? 130 : fail(ok ? o.out + ": cannot write" : error);
    }
    fs::rename(part, o.out, ec);
    if (ec) return fail(o.out + ": " + ec.message());

    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "render-batch: %lld pairs in %.2f s, %.1f pairs/s\n", static_cast<long long>(stats.pairs), secs,
                 secs > 0.0 ? double(stats.pairs) / secs : 0.0);
    return 0;
}

}  // namespace sonora::analyze::app

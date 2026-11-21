// SPDX-License-Identifier: GPL-3.0-or-later
//
// neural-render: the offline data generator and kernel runner of the neural
// training pipeline (ADR-0321 §2). Not a plugin, not run by the engine.
//
//   neural-render render JOB.json OUTDIR
//       Renders each set of the job through the named processor at the job's
//       settings: OUTDIR/<set>.in.wav and <set>.out.wav (mono, 32-bit float,
//       the job's rate, latency removed) and OUTDIR/render.json.
//   neural-render model FILE.nam IN.wav OUT.wav [--generic] [--block N]
//       Runs a `.nam` through common/dsp/neural's kernel, as the product
//       does, for the trainer's export-parity check.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/json/json.h"
#include "sonora/measure/measure.h"
#include "sonora/neural_render/render.h"

namespace {

using namespace sonora;

int fail(const std::string& why) {
    std::fprintf(stderr, "neural-render: %s\n", why.c_str());
    return 1;
}

bool read_text(const std::string& path, std::string* out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

int cmd_render(const std::string& job_path, const std::string& dir) {
    std::string text, err;
    if (!read_text(job_path, &text)) return fail("cannot read " + job_path);
    neural_render::Job job;
    if (!neural_render::parse_job(text, &job, &err)) return fail(err);
    json::Value report = json::Value::object();
    report.set("processor", json::Value::string(job.processor));
    report.set("rate", json::Value::integer(static_cast<std::int64_t>(job.rate)));
    json::Value sets = json::Value::object();
    for (const neural_render::SetSpec& set : job.sets) {
        const std::vector<float> in = neural_render::build_set(set, job.rate, job.gap_seconds);
        neural_render::Rendered r;
        if (!neural_render::render_through(job, in, &r, &err)) return fail(err);
        const std::string base = dir + "/" + set.name;
        if (!measure::write_wav_f32(base + ".in.wav", {r.in}, job.rate) ||
            !measure::write_wav_f32(base + ".out.wav", {r.out}, job.rate))
            return fail("cannot write " + base + ".{in,out}.wav (does the directory exist?)");
        json::Value s = json::Value::object();
        s.set("frames", json::Value::integer(static_cast<std::int64_t>(r.in.size())));
        s.set("latency", json::Value::integer(r.latency));
        sets.set(set.name, s);
        std::printf("%s: %zu frames, latency %u removed\n", set.name.c_str(), r.in.size(), r.latency);
    }
    report.set("sets", sets);
    std::string out;
    if (!json::write(report, out, err)) return fail(err);
    std::ofstream f(dir + "/render.json", std::ios::binary);
    f << out << "\n";
    return f ? 0 : fail("cannot write render.json");
}

int cmd_model(int argc, char** argv) {
    if (argc < 5) return fail("usage: model FILE.nam IN.wav OUT.wav [--generic] [--block N]");
    bool generic = false;
    std::uint32_t block = 128;
    for (int i = 5; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--generic") {
            generic = true;
        } else if (a == "--block" && i + 1 < argc) {
            block = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else {
            return fail("unknown argument " + a);
        }
    }
    measure::Chans in;
    double fs = 0.0;
    std::string err;
    if (!measure::read_wav_f32(argv[3], in, fs, err)) return fail(err);
    if (in.size() != 1) return fail("the input must be mono");
    std::vector<float> out;
    double rate = 0.0;
    if (!neural_render::run_nam(argv[2], in[0], block, generic, &out, &rate, &err)) return fail(err);
    if (rate != fs) std::fprintf(stderr, "neural-render: warning: the model's rate %.0f is not the input's %.0f\n", rate, fs);
    return measure::write_wav_f32(argv[4], {out}, fs) ? 0 : fail(std::string("cannot write ") + argv[4]);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 4 && std::string(argv[1]) == "render") return cmd_render(argv[2], argv[3]);
    if (argc >= 2 && std::string(argv[1]) == "model") return cmd_model(argc, argv);
    return fail("usage: render JOB.json OUTDIR | model FILE.nam IN.wav OUT.wav [--generic] [--block N]");
}

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The training-data generator (plan ai.neural_models S2b): seeded signals
// are reproducible, the processor's reported latency is removed exactly, the
// job file refuses what it cannot run, and the kernel runner gives the NAM
// reference's numbers (the 1e-5 bar of ADR-0111) in any block size.
//
//   test_native_neural_render DATA_DIR   (plugins/native/ampcab/tests/data)
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "sonora/neural_render/render.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora::neural_render;

constexpr double kFs = 48000.0;

std::vector<float> read_f32(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<float> x;
    unsigned char b[4];
    while (f.read(reinterpret_cast<char*>(b), 4)) {
        const std::uint32_t u = static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
                                (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
        float v;
        std::memcpy(&v, &u, sizeof v);
        x.push_back(v);
    }
    return x;
}

float peak(const std::vector<float>& x) {
    float p = 0.0f;
    for (float v : x) p = std::max(p, std::fabs(v));
    return p;
}

double db(double lin) { return 20.0 * std::log10(lin); }

// Period in samples of the strongest autocorrelation peak between the lags
// of 50 Hz and 1 kHz, over the first half second.
double period_of(const std::vector<float>& x) {
    const std::size_t n = static_cast<std::size_t>(0.5 * kFs);
    double best = 0.0, best_lag = 0.0;
    for (std::size_t lag = static_cast<std::size_t>(kFs / 1000.0); lag < static_cast<std::size_t>(kFs / 50.0); ++lag) {
        double s = 0.0;
        for (std::size_t i = 0; i + lag < n; ++i) s += static_cast<double>(x[i]) * x[i + lag];
        if (s > best) {
            best = s;
            best_lag = static_cast<double>(lag);
        }
    }
    return best_lag;
}

SignalSpec spec(const char* kind) {
    SignalSpec s;
    s.kind = kind;
    return s;
}

int test_signals() {
    SetSpec set;
    set.name = "t";
    SignalSpec pluck = spec("pluck");
    pluck.notes = 3;
    pluck.seconds = 0.5;
    pluck.seed = 7;
    pluck.count = 2;
    SignalSpec noise = spec("noise");
    noise.seconds = 1.0;
    noise.seed = 3;
    SignalSpec sweep = spec("sweep");
    sweep.seconds = 0.5;
    set.signals = {pluck, noise, sweep, spec("level_ramp"), spec("sine")};
    const std::vector<float> a = build_set(set, kFs, 0.1);
    const std::vector<float> b = build_set(set, kFs, 0.1);
    CHECK(a == b);  // seeded: bit for bit
    CHECK(a.size() > static_cast<std::size_t>(3 * kFs));
    for (float v : a) CHECK(std::isfinite(v) && std::fabs(v) <= 1.0f);
    SetSpec other = set;
    other.signals[0].seed = 8;
    CHECK(build_set(other, kFs, 0.1) != a);  // another seed, another take

    // A plucked A3 sounds at 220 Hz (within a sample of the lag, 1 %), at the level asked for.
    SignalSpec one = spec("pluck");
    one.midi_min = one.midi_max = 57;
    one.dbfs_min = one.dbfs_max = -12.0;
    one.seconds = 1.0;
    const std::vector<float> note = synthesize(one, kFs);
    CHECK(std::fabs(db(peak(note)) - -12.0) < 0.01);
    CHECK(std::fabs(period_of(note) - kFs / 220.0) < kFs / 220.0 * 0.01);

    SignalSpec ramp = spec("level_ramp");
    ramp.seconds = 2.0;
    ramp.dbfs = -40.0;
    ramp.dbfs_to = -6.0;
    const std::vector<float> r = synthesize(ramp, kFs);
    CHECK(peak(std::vector<float>(r.begin(), r.begin() + 4800)) < 0.03f);
    CHECK(db(peak(std::vector<float>(r.end() - 4800, r.end()))) > -8.0);
    return 0;
}

const char kJob[] = R"({"processor":"tube","rate":48000,"block":128,"gap_seconds":0.05,
  "params":{"drive":12,"auto_level":1,"quality":1},
  "sets":{"s":[{"kind":"sine","f1":1000,"dbfs":-40,"seconds":0.5}]}})";

int test_job() {
    Job job;
    std::string err;
    CHECK(parse_job(kJob, &job, &err));
    CHECK(job.sets.size() == 1 && job.params.size() == 3);
    const char* bad[] = {
        R"({"processor":"tube","sets":{"s":[{"kind":"theremin"}]}})",
        R"({"processor":"tube","sets":{}})",
        R"({"sets":{"s":[]}})",
        R"({"processor":"tube","params":{"drive":"loud"},"sets":{"s":[]}})",
        R"({"processor":"tube","rate":1,"sets":{"s":[]}})",
        R"({"processor":"tube","sets":{"s":[{"kind":"sine","seconds":-1}]}})",
        "{",
    };
    for (const char* t : bad) {
        Job j;
        std::string e;
        CHECK(!parse_job(t, &j, &e));
        CHECK(!e.empty());
    }
    Job unknown = job;
    unknown.processor = "no-such";
    Rendered r;
    CHECK(!render_through(unknown, {0.0f}, &r, &err) && !err.empty());
    Job badparam = job;
    badparam.params.emplace_back("no_such_param", 1.0);
    CHECK(!render_through(badparam, {0.0f}, &r, &err) && err.find("no_such_param") != std::string::npos);
    return 0;
}

// The tube at 4x oversampling has latency; at "off" it has none. A quiet
// sine is the same through both but for the oversampler's own response, so
// once the latency is removed the two must line up to the sample.
int test_latency() {
    Job job;
    std::string err;
    CHECK(parse_job(kJob, &job, &err));
    SetSpec set = job.sets[0];
    const std::vector<float> in = build_set(set, kFs, 0.05);
    Rendered oversampled, direct;
    CHECK(render_through(job, in, &oversampled, &err));
    Job off = job;
    for (auto& kv : off.params)
        if (kv.first == "quality") kv.second = 3.0;
    CHECK(render_through(off, in, &direct, &err));
    CHECK(oversampled.latency > 0 && direct.latency == 0);
    CHECK(oversampled.out.size() == in.size() && direct.out.size() == in.size());
    // Lag of the best match between the two, +-8 samples.
    int best_lag = 99;
    double best = -1.0;
    for (int lag = -8; lag <= 8; ++lag) {
        double s = 0.0;
        for (std::size_t i = 400; i + 400 < in.size(); ++i)
            s += static_cast<double>(oversampled.out[i]) * direct.out[static_cast<std::size_t>(static_cast<long>(i) + lag)];
        if (s > best) {
            best = s;
            best_lag = lag;
        }
    }
    CHECK(best_lag == 0);
    // Rendering twice gives the same bits (fixed noise seeds, fresh instance).
    Rendered again;
    CHECK(render_through(job, in, &again, &err));
    CHECK(again.out == oversampled.out);
    return 0;
}

// The runner against the NAM reference's outputs: any block size, generic or
// SIMD table, same numbers.
int test_run_nam(const std::string& dir) {
    const std::vector<float> in = read_f32(dir + "/input.f32");
    CHECK(in.size() == 8192);
    for (const char* name : {"lstm_1x16", "tiny"}) {
        const std::vector<float> ref = read_f32(dir + "/" + name + ".ref.f32");
        CHECK(ref.size() == in.size());
        for (std::uint32_t block : {128u, 37u, 1024u}) {
            for (bool generic : {true, false}) {
                std::vector<float> out;
                double rate = 0.0;
                std::string err;
                CHECK(run_nam(dir + "/" + name + ".nam", in, block, generic, &out, &rate, &err));
                double worst = 0.0;
                for (std::size_t i = 0; i < in.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - ref[i]));
                if (worst > 1e-5) std::fprintf(stderr, "%s block %u generic %d: max diff %.3g\n", name, block, generic, worst);
                CHECK(worst <= 1e-5);
            }
        }
    }
    std::vector<float> out;
    double rate = 0.0;
    std::string err;
    CHECK(!run_nam(dir + "/missing.nam", in, 128, false, &out, &rate, &err) && !err.empty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_native_neural_render DATA_DIR\n");
        return 2;
    }
    if (int rc = test_signals()) return rc;
    if (int rc = test_job()) return rc;
    if (int rc = test_latency()) return rc;
    if (int rc = test_run_nam(argv[1])) return rc;
    std::printf("native_neural_render: ok\n");
    return 0;
}

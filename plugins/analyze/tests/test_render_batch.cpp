// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze render-batch` (ADR-0310, plan P2): the exit code of every
// refusal, a run on a tiny synthetic source, byte-identical output for the
// same job, a different seed giving different pairs, a shard equal to the same
// rows of the whole run, a WAV source, and a cancel that leaves no file.
// Tiny synthetic signals only; the command's source is compiled into this test.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "sonora/json/json.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace fs = std::filesystem;

namespace {

std::atomic<bool> g_cancel{false};

int run(const std::vector<std::string>& args) { return app::run_render_batch_command(args, g_cancel); }

std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void spit(const std::string& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << text;
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> v;
    std::stringstream ss(text);
    for (std::string l; std::getline(ss, l);) v.push_back(l);
    return v;
}

std::string job_text(int seed, int count, const std::string& source = R"({"kind":"synthetic","seconds":1.5})") {
    return std::string(R"({"schema":1,"class":"guitar","seed":)") + std::to_string(seed) + R"(,"count":)" +
           std::to_string(count) + R"(,"source":)" + source + "}";
}

void test_refusals(const std::string& dir) {
    check(run({}) == 2, "no arguments is usage (2)");
    check(run({dir + "/j.json"}) == 2, "no --out is usage (2)");
    check(run({"--out", dir + "/o.jsonl"}) == 2, "no job is usage (2)");
    check(run({"a.json", "b.json", "--out", "o"}) == 2, "two jobs is usage (2)");
    check(run({"a.json", "--out", "o", "--bogus", "x"}) == 2, "an unknown option is usage (2)");
    check(run({"a.json", "--out", "o", "--count", "0"}) == 2, "--count 0 is usage (2)");
    check(run({dir + "/nothing.json", "--out", dir + "/o.jsonl"}) == 1, "a missing job fails (1)");
    const std::string bad[] = {"{", "[]", R"({"count":2,"colour":"red"})", R"({"seed":1})",
                               R"({"count":2,"class":"not-a-class"})", R"({"count":0})",
                               R"({"count":2,"source":{"kind":"synthetic","seconds":99}})",
                               R"({"count":2,"source":{"kind":"wav"}})"};
    for (const auto& b : bad) {
        spit(dir + "/bad.json", b);
        check(run({dir + "/bad.json", "--out", dir + "/o.jsonl"}) == 1, "a bad job fails (1): " + b);
        check(!fs::exists(dir + "/o.jsonl"), "a refused job writes no file");
    }
}

void test_rows_and_determinism(const std::string& dir) {
    spit(dir + "/a.json", job_text(5, 4));
    check(run({dir + "/a.json", "--out", dir + "/a1.jsonl"}) == 0, "the run succeeds");
    check(run({dir + "/a.json", "--out", dir + "/a2.jsonl"}) == 0, "the same job again");
    const std::string a1 = slurp(dir + "/a1.jsonl");
    check(!a1.empty() && a1 == slurp(dir + "/a2.jsonl"), "same job, same bytes");
    check(!fs::exists(dir + "/a1.jsonl.part"), "no .part file is left");

    const auto lines = lines_of(a1);
    check(lines.size() == 5, "a header and four rows");
    sonora::json::Value h, r;
    sonora::json::Error e;
    const bool parsed = lines.size() == 5 && sonora::json::parse(lines[0], h, e) && sonora::json::parse(lines[1], r, e);
    check(parsed, "lines parse");
    const auto* dims = parsed ? h.find("dims") : nullptr;
    const auto* feats = parsed ? h.find("features") : nullptr;
    check(dims && feats && !dims->items().empty(), "the header names the columns");
    if (!dims || !feats || !r.find("u") || !r.find("f")) return;
    std::size_t width = 0;
    for (const auto& f : feats->items()) {
        const std::string& s = f.text();
        width += std::stoul(s.substr(s.rfind('[') + 1)) + 1;  // the values, then the validity flag
    }
    check(r.find("u")->items().size() == dims->items().size(), "a row has one u per dim");
    check(r.find("f")->items().size() == width, "a row has the header's feature width");
    for (const auto& x : r.find("u")->items()) {
        float v = -1.0f;
        check(x.to_float(v) && v >= 0.0f && v <= 1.0f, "u is in [0, 1]");
    }

    spit(dir + "/b.json", job_text(6, 4));
    check(run({dir + "/b.json", "--out", dir + "/b.jsonl"}) == 0, "another seed");
    check(slurp(dir + "/b.jsonl") != a1, "another seed gives other pairs");

    // Pair i depends on (seed, i) alone: a shard is the same rows.
    check(run({dir + "/a.json", "--out", dir + "/shard.jsonl", "--first", "2", "--count", "2"}) == 0, "a shard");
    const auto shard = lines_of(slurp(dir + "/shard.jsonl"));
    check(shard.size() == 3 && shard[1] == lines[3] && shard[2] == lines[4], "the shard's rows equal the whole run's rows 2 and 3");
}

void test_wav_source(const std::string& dir) {
    check(write_wav(dir + "/clip.wav", synth_di(2.0, 3, 0.6)), "write the clip");
    const std::string src = std::string(R"({"kind":"wav","path":")") + dir + R"(/clip.wav","end_s":1.5})";
    spit(dir + "/w.json", job_text(9, 2, src));
    check(run({dir + "/w.json", "--out", dir + "/w.jsonl"}) == 0, "a WAV source renders");
    check(lines_of(slurp(dir + "/w.jsonl")).size() == 3, "header and two rows from the WAV");
    spit(dir + "/w2.json", job_text(9, 2, std::string(R"({"kind":"wav","path":")") + dir + R"(/missing.wav"})"));
    check(run({dir + "/w2.json", "--out", dir + "/w2.jsonl"}) == 1, "a missing WAV fails (1)");
}

void test_cancel(const std::string& dir) {
    spit(dir + "/c.json", job_text(5, 4));
    g_cancel.store(true);
    check(run({dir + "/c.json", "--out", dir + "/c.jsonl"}) == 130, "a cancelled run exits 130");
    g_cancel.store(false);
    check(!fs::exists(dir + "/c.jsonl") && !fs::exists(dir + "/c.jsonl.part"), "a cancelled run leaves no file");
}

}  // namespace

int main() {
    const std::string dir = scratch_dir("render_batch");
    test_refusals(dir);
    test_rows_and_determinism(dir);
    test_wav_source(dir);
    test_cancel(dir);
    if (failures() == 0) std::puts("render_batch: all checks passed");
    return failures() == 0 ? 0 : 1;
}

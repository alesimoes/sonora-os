// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze reference-fx` end to end on a tiny synthetic reference
// (ADR-0339; plan §7 T6 and T8): exit codes, the report it writes through the
// merged contract, the classical-separation cap, the privacy rule (no path in
// the report), the sha256 identity, and byte-identical output for the same
// file and seed. The command is compiled into this test, so no subprocess.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "sonora/analyze/refx_report_json.h"
#include "sonora/sha256.h"
#include "sonora/wav_writer.h"

namespace {

namespace fs = std::filesystem;
using namespace sonora::analyze;
using sonora::analyze::app::run_reference_fx_command;

int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

struct Dir {
    fs::path path = fs::temp_directory_path() / ("sonora_refx_cli_" + std::to_string(std::rand()));
    Dir() { fs::create_directories(path); }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    std::string at(const std::string& n) const { return (path / n).string(); }
};

// 4 s of stereo: a decaying 220 Hz tone plus seeded noise on L and R.
bool write_reference(const std::string& path) {
    sonora::WavWriter w;
    if (!w.open(path, 44100, 2, sonora::WavWriter::Format::Float32, 0)) return false;
    const std::size_t frames = 4 * 44100;
    std::vector<float> x(frames * 2);
    unsigned s = 12345u;
    auto rnd = [&s] {
        s = s * 1664525u + 1013904223u;
        return float(s >> 8) / float(1u << 24) - 0.5f;
    };
    for (std::size_t i = 0; i < frames; ++i) {
        const float tone = 0.3f * float(std::sin(2.0 * M_PI * 220.0 * double(i) / 44100.0)) *
                           float(std::exp(-double(i % 22050) / 6000.0));
        x[i * 2] = tone + 0.05f * rnd();
        x[i * 2 + 1] = 0.6f * tone + 0.05f * rnd();
    }
    return w.write(x.data(), frames) && w.close();
}

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int run(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    return run_reference_fx_command(args, cancel);
}

void test_usage_and_errors() {
    std::atomic<bool> no{false};
    check(run({}, no) == 2, "no arguments: usage");
    check(run({"x.wav", "--roles", "banjo"}, no) == 2, "an unknown role: usage");
    check(run({"x.wav", "--dry", "vocal"}, no) == 2, "--dry without FILE: usage");
    check(run({"x.wav", "--tempo", "fast"}, no) == 2, "a bad tempo: usage");
    check(run({"/nonexistent/nothing.wav", "--method", "hpss"}, no) == 1, "a missing file: failed");
}

void test_report() {
    Dir d;
    const std::string wav = d.at("reference_mix.wav");
    check(write_reference(wav), "fixture written");
    std::atomic<bool> no{false};
    const std::string out1 = d.at("r1.json"), out2 = d.at("r2.json");
    const std::vector<std::string> base = {wav, "--method", "hpss", "--no-clock", "--seed", "7", "--renders", "12"};
    auto args = [&](const std::string& out) {
        auto a = base;
        a.push_back("--out");
        a.push_back(out);
        return a;
    };
    check(run(args(out1), no) == 0, "report: exit 0 on the classical path");
    check(run(args(out2), no) == 0, "report: second run exit 0");
    const std::string t1 = slurp(out1), t2 = slurp(out2);
    check(!t1.empty() && t1 == t2, "determinism (T6): same file and seed, byte-identical report");

    RefxReport r;
    std::string error;
    check(parse_refx_report(t1, r, error), "report: parses through the merged contract");
    check(r.reference.sha256 == sonora::sha256_hex(slurp(wav)), "report: identity is the sha256 of the file bytes");
    check(r.separation.model.empty() && r.separation.stems.size() == 2, "report: the classical split, two stems");
    check(t1.find("reference_mix") == std::string::npos && t1.find(d.path.string()) == std::string::npos,
          "privacy (T8): no file name or path in the report");
    check(r.search.seed == 7 && r.search.time_s == 0.0, "report: the seed is kept, no clock with --no-clock");
    bool searched = false, overclaim = false;
    for (const auto& st : r.stems)
        for (const auto& e : st.effects) {
            searched = searched || e.method == RefxMethod::Search;
            overclaim = overclaim || e.grade == RefxGrade::Matched || e.grade == RefxGrade::Exact;
        }
    check(searched, "report: at least one effect was refined by the search");
    check(!overclaim, "report: classical separation, no row claims Matched");
}

void test_cancel() {
    Dir d;
    const std::string wav = d.at("c.wav");
    check(write_reference(wav), "cancel: fixture written");
    std::atomic<bool> stop{true};
    check(run({wav, "--method", "hpss", "--out", d.at("c.json")}, stop) == 130, "cancel: exit 130");
    check(!fs::exists(d.at("c.json")), "cancel: no report written");
}

}  // namespace

int main() {
    test_usage_and_errors();
    test_report();
    test_cancel();
    if (g_failures) std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}

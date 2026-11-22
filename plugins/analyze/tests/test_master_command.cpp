// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze master` (ADR-0318): exit codes and the report, with the
// command's source compiled in so no subprocess is needed. Usage mistakes are
// 2, an unreadable file 1, a cancel 130, and a run writes a report the strict
// parser accepts, on the default target (-12 LUFS, -2 dBTP), a destination,
// or a custom one; a reference curve is a file whose name is echoed.
#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "commands.h"
#include "master_synth.h"
#include "sonora/analyze/master_report.h"
#include "sonora/wav_writer.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mtest;
namespace fs = std::filesystem;

namespace {

int run(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    return sonora::analyze::app::run_master_command(args, cancel);
}

bool write_wav(const std::string& path, const StereoBuffer& b) {
    fs::remove(path);
    sonora::WavWriter w;
    if (!w.open(path, static_cast<uint32_t>(b.sample_rate), 2, sonora::WavWriter::Format::Float32, 0)) return false;
    std::vector<float> inter(b.left.size() * 2);
    for (std::size_t i = 0; i < b.left.size(); ++i) {
        inter[2 * i] = b.left[i];
        inter[2 * i + 1] = b.right[i];
    }
    const bool ok = w.write(inter.data(), b.left.size());
    w.close();
    return ok;
}

bool read_report(const std::string& path, MasterReport& r) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string err;
    const bool ok = parse_master_report(ss.str(), r, err);
    if (!ok) std::fprintf(stderr, "report: %s\n", err.c_str());
    return ok;
}

}  // namespace

int main() {
    // The command reads ADR-0046's table, the search's second first guess, the way the binary does.
    setenv("SONORA_ANALYZE_RULES", RULES_PATH, 1);
    const std::atomic<bool> no_cancel{false};
    std::atomic<bool> cancel{true};

    check(run({}, no_cancel) == 2, "no arguments: usage, 2");
    check(run({"a.wav", "b.wav"}, no_cancel) == 2, "two mixes: usage, 2");
    check(run({"a.wav", "--nonsense", "1"}, no_cancel) == 2, "an unknown option: 2");
    check(run({"a.wav", "--target-lufs"}, no_cancel) == 2, "an option with no value: 2");
    check(run({"a.wav", "--target-lufs", "loud"}, no_cancel) == 2, "a figure that is not a number: 2");
    check(run({"a.wav", "--target-lufs", "-40"}, no_cancel) == 2, "a custom target out of range: 2");
    check(run({"a.wav", "--ceiling", "0"}, no_cancel) == 2, "a ceiling out of range: 2");
    check(run({"a.wav", "--destination", "radio"}, no_cancel) == 2, "an unknown destination: 2");
    check(run({"a.wav", "--region", "9:3"}, no_cancel) == 2, "a region that ends before it starts: 2");
    check(run({"nothing_here.wav", "--quick"}, no_cancel) == 1, "a file that is not there: 1");

    MixSpec m;
    m.seconds = 8.0;
    m.bump_db = 4.0;
    m.lufs = -18.0;
    m.seed = 31;
    const StereoBuffer mix = make_mix(m);
    const std::string wav = "analyze_master_cmd_mix.wav", ref = "analyze_master_cmd_ref.wav",
                      out = "analyze_master_cmd_report.json";
    check(write_wav(wav, mix), "test mix written");
    MixSpec rs;
    rs.seconds = 6.0;
    rs.shelf_db = -6.0;
    check(write_wav(ref, make_mix(rs)), "test reference written");

    check(run({wav, "--quick"}, cancel) == 130, "cancelled before the work: 130");
    check(!fs::exists(out), "and no report left behind");

    fs::remove(out);
    check(run({wav, "--quick", "--out", out}, no_cancel) == 0, "default run writes a report: 0");
    MasterReport r;
    check(read_report(out, r), "the report parses");
    check(r.target.destination == MasterDestination::Sonora && r.target.lufs == -12.0 && r.target.ceiling_dbtp == -2.0,
          "the default target is -12 LUFS, -2 dBTP");
    check(r.curve == CurveSource::Sonora, "on the Sonora curve");
    check(r.seed_used == "analytic" || r.seed_used == "rules", "the report names the first guess it grew from: " + r.seed_used);
    check(r.evaluations > 0 && r.evaluations <= kMasterSearchBudgetQuick, "--quick: at most 40 renders");
    check(std::fabs(r.after.integrated_lufs - -12.0) <= 0.5, "and it lands: " + std::to_string(r.after.integrated_lufs));

    fs::remove(out);
    check(run({wav, "--quick", "--destination", "streaming", "--target-lufs", "-16", "--ceiling", "-1.5", "--region", "1:7",
               "--curve", ref, "--out", out},
              no_cancel) == 0,
          "a custom target, a region and a reference curve: 0");
    check(read_report(out, r) && r.target.destination == MasterDestination::Custom && r.target.lufs == -16.0 &&
              r.target.ceiling_dbtp == -1.5 && r.curve == CurveSource::Reference,
          "figures that are no destination's make it custom, on the reference's shape");

    fs::remove(wav);
    fs::remove(ref);
    fs::remove(out);
    if (failures()) return 1;
    std::puts("analyze_master_command: ok");
    return 0;
}

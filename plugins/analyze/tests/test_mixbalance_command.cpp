// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze mixbalance` (ADR-0315 §1, ADR-0046): the exit codes, the
// manifest and its refusals, the report it writes parsing through the strict
// contract, the genre and reference targets, the region, the leader, the
// "already within tolerance" message and the cancel flag, run in process
// through the command's own entry point on WAV files of the synthetic mixes.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "mixbalance_synth.h"
#include "sonora/analyze/mix_balance_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace app = sonora::analyze::app;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

void put(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary | std::ios::trunc) << text; }

// Writes the tracks as WAVs and their manifest; returns the manifest path.
std::string write_session(const std::string& dir, const std::vector<MixTrackInput>& tracks, const char* leader = nullptr) {
    std::string m = "{\"tracks\": [";
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const std::string file = tracks[i].track_id + ".wav";
        check(write_wav(dir + "/" + file, tracks[i].audio), "wav written: " + file);
        m += std::string(i ? ", " : "") + "{\"id\": \"" + tracks[i].track_id + "\", \"file\": \"" + file + "\"";
        if (leader && tracks[i].track_id == leader) m += ", \"leader\": true";
        m += "}";
    }
    m += "]}";
    put(dir + "/manifest.json", m);
    return dir + "/manifest.json";
}

int run(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    std::fprintf(stderr, "---- mixbalance");
    for (const auto& a : args) std::fprintf(stderr, " %s", a.c_str());
    std::fprintf(stderr, "\n");
    return app::run_mixbalance_command(args, cancel);
}

bool report_of(const std::string& path, MixBalanceReport& r) {
    std::string err;
    const bool ok = parse_mix_balance_report(slurp(path), MixLimits{}, r, err);
    check(ok, "the report passes its own strict parser: " + err);
    return ok;
}

}  // namespace

int main() {
    ::setenv("SONORA_MIX_TARGETS", MIXBALANCE_TARGETS, 1);
    ::setenv("SONORA_DSP_QUICK", "1", 1);
    const std::atomic<bool> go{false}, stop{true};
    const std::string dir = scratch_dir("mixbalance_command");

    // Usage and manifest refusals.
    check(run({}, go) == 2, "no arguments: usage");
    check(run({"--tracks"}, go) == 2, "a flag without its value: usage");
    check(run({"--tracks", "m.json", "--target", "polka"}, go) == 2, "an unknown genre: usage");
    check(run({"--tracks", "m.json", "--target", "rock", "--reference", "r.wav"}, go) == 2, "--target and --reference exclude each other");
    check(run({"--tracks", "m.json", "--region", "5:2"}, go) == 2, "a backwards region: usage");
    check(run({"--tracks", dir + "/nothing.json"}, go) == 1, "a missing manifest fails");
    put(dir + "/bad.json", "{\"tracks\": [{\"id\": \"1\"}]}");
    check(run({"--tracks", dir + "/bad.json"}, go) == 1, "a manifest track without a file fails");
    put(dir + "/twice.json", "{\"tracks\": [{\"id\": \"1\", \"file\": \"a.wav\"}, {\"id\": \"1\", \"file\": \"b.wav\"}]}");
    check(run({"--tracks", dir + "/twice.json"}, go) == 1, "a duplicate track id fails");
    put(dir + "/missing.json", "{\"tracks\": [{\"id\": \"1\", \"file\": \"gone.wav\"}]}");
    check(run({"--tracks", dir + "/missing.json"}, go) == 1, "a track file that is not there fails");

    // A mix heavy at 200-400 Hz, a genre target, the bass starred, a region.
    Sources heavy;
    heavy.pad_low_db = 6.0;
    const std::string manifest = write_session(dir, standard_tracks(heavy), "bass");
    const std::string out = dir + "/report.json";
    check(run({"--tracks", manifest, "--target", "flat", "--region", "1:9", "--out", out}, go) == 0, "a genre run succeeds");
    MixBalanceReport r;
    if (report_of(out, r)) {
        check(r.target == "flat" && r.target_provisional && r.reference.empty(), "the flat target, labelled provisional");
        check(r.region_start_s == 1.0 && std::fabs(r.region_end_s - 9.0) < 0.01, "the region is reported");
        check(r.proposal.leader == "bass", "the starred track is the leader");
        check(r.evaluations > 0 && r.before.tracks.size() == 4 && r.after.tracks.size() == 4, "before and after are measured");
        std::string e;
        check(mix_proposal_valid(r.proposal, MixLimits{}, e), "the proposal is inside the limits: " + e);
    }
    check(run({"--tracks", manifest, "--target", "auto", "--out", out}, go) == 0, "auto resolves a curve");
    if (report_of(out, r)) check(r.target != "auto" && r.target != "reference", "auto names the curve it chose: " + r.target);

    // Reference mode: the balanced mix's own recording; the heavy mix is pulled toward it.
    const std::vector<MixTrackInput> balanced = standard_tracks({});
    check(write_wav(dir + "/ref.wav", sum_tracks(balanced)), "reference written");
    check(run({"--tracks", manifest, "--reference", dir + "/ref.wav", "--out", out}, go) == 0, "a reference run succeeds");
    if (report_of(out, r)) {
        check(r.target == "reference" && r.reference == "ref.wav" && !r.target_provisional, "the reference target, by file name only");
        check(!r.proposal.empty(), "the heavy mix gets a proposal");
    }
    // ...and the balanced mix against its own recording has nothing to do.
    std::filesystem::create_directories(dir + "/balanced");
    const std::string balanced_manifest = write_session(dir + "/balanced", balanced);
    check(run({"--tracks", balanced_manifest, "--reference", dir + "/ref.wav", "--out", out}, go) == 0, "the balanced run succeeds");
    if (report_of(out, r)) {
        check(r.proposal.empty(), "nothing is proposed");
        check(r.message.find("mix already within tolerance") != std::string::npos, "the report says so: " + r.message);
    }

    // A reference too short to measure, and a cancel, both leave no report.
    MonoBuffer tiny = part_noise({{100, 5000}}, 0.1, 1.0, 3);
    check(write_wav(dir + "/tiny.wav", tiny), "tiny reference written");
    check(run({"--tracks", manifest, "--reference", dir + "/tiny.wav", "--out", dir + "/none.json"}, go) == 1, "a reference too short fails");
    check(run({"--tracks", manifest, "--target", "flat", "--out", dir + "/cancelled.json"}, stop) == 130, "cancel: 130");
    check(slurp(dir + "/cancelled.json").empty(), "a cancelled run writes no report");

    if (failures() == 0) std::puts("test_analyze_mixbalance_command: ok");
    return failures() == 0 ? 0 : 1;
}

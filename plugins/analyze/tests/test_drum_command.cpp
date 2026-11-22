// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch-drum command (ADR-0325 §5): exit codes, what it refuses and
// the files it writes. The command's source is compiled into this test, so
// the exit codes and the cancel flag run without a subprocess.
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "commands.h"
#include "drum_synth.h"
#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/tonematch_drum.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace fs = std::filesystem;

namespace {

std::atomic<bool> g_cancel{false};

int run(const std::vector<std::string>& a) { return app::run_tonematch_drum_command(a, g_cancel); }

std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

}  // namespace

int main() {
    setenv("SONORA_DSP_QUICK", "1", 1);
    const std::string dir = scratch_dir("drum_command");
    const std::string ref = dir + "/ref.wav", own = dir + "/own.wav", snr = dir + "/snare.wav", few = dir + "/few.wav";
    MonoBuffer chain_out;
    check(render_through(chain_of({step("transient", {{"attack", 6.0}}),
                                   step("eq", {{"bell3_on", 1.0}, {"bell3_freq", 3000.0}, {"bell3_gain", 6.0}})}),
                         synth_kicks(KickVoice{}, 12.0, 3), chain_out),
          "reference renders");
    check(write_wav(ref, chain_out) && write_wav(own, synth_kicks(KickVoice{}, 12.0, 11, 0.9)) &&
              write_wav(snr, synth_snares(SnareVoice{}, 12.0, 5)) && write_wav(few, synth_kicks(KickVoice{}, 5.5, 3, 1.6)),
          "fixtures are written");
    const std::string session = dir + "/session", out = dir + "/report.json";
    const std::vector<std::string> base = {ref, "--class", "kick", "--region", "0:12", "--track", own, "--session", session, "--out", out};
    auto with = [&](std::vector<std::string> extra) {
        std::vector<std::string> a = base;
        a.insert(a.end(), extra.begin(), extra.end());
        return a;
    };

    check(run({}) == 2, "no arguments: usage (2)");
    check(run({ref, "--region", "0:12", "--track", own, "--session", session}) == 2, "no class: usage (2)");
    check(run({ref, "--class", "guitar", "--region", "0:12", "--track", own, "--session", session}) == 2, "guitar is not a drum class (2)");
    check(run({ref, "--class", "kick", "--region", "0:3", "--track", own, "--session", session}) == 2, "a 3 s region is refused (2)");
    check(run(with({"--voice", "on"})) == 1, "Voice is refused, named (1)");
    check(run(with({"--mode", "capture"})) == 1, "capture is refused, named (1)");
    check(run({ref, "--class", "kick", "--region", "0:12", "--track", dir + "/nothing.wav", "--session", session}) == 1, "a missing file (1)");
    check(run({ref, "--class", "kick", "--region", "0:12", "--track", snr, "--session", session, "--out", out}) == 1,
          "a snare track under Kick (1)");
    check(run({few, "--class", "kick", "--region", "0:5.5", "--track", own, "--session", session, "--out", out}) == 1, "too few hits (1)");
    g_cancel = true;
    check(run(base) == 130, "cancelled before the work (130)");
    g_cancel = false;

    check(run(base) == 0, "the kick fit runs (0)");
    TonematchDrumReport rep;
    const auto refusals = parse_drum_report(slurp(out), rep);
    check(refusals.empty(), "the report passes its parser" + std::string(refusals.empty() ? "" : ": " + refusals[0]));
    check(rep.cls == InstrumentClass::Kick && rep.hits_used >= kMinCleanHits && !rep.voice_enabled, "class, hits, no Voice");
    for (const char* f : {"drum_chain.json", "owner_hits.json", "reference_hits.json"})
        check(fs::exists(fs::path(session) / "tonematch" / f), std::string(f) + " is written");
    HitMap hm;
    check(parse_hit_map(slurp(session + "/tonematch/reference_hits.json"), hm).empty() && hm.used() == rep.hits_used,
          "the hit strip file parses and agrees with the report");
    if (failures() == 0) std::puts("drum command: all passed");
    return failures() == 0 ? 0 : 1;
}

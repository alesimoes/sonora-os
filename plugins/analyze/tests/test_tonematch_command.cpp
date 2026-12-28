// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze tonematch` as a command (ADR-0309 §1, ADR-0046): the exit
// code of every refusal, and one run end to end on synthetic WAV files (the
// command's source is compiled into this test, like test_key, so the exit
// codes and the cancel flag run without a subprocess). The messages on stderr
// are checked by the CLI tests in cmake/tonematch.cmake, which run the real
// binary.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "sonora/analyze/tonematch_report.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;

namespace {

std::atomic<bool> g_cancel{false};

int run(const std::vector<std::string>& args) { return app::run_tonematch_command(args, g_cancel); }

std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void test_refusals(const std::string& dir) {
    check(run({}) == 2, "no arguments is usage (2)");
    check(run({"ref.wav", "--region", "0:10"}) == 2, "no --di is usage (2)");
    check(run({"ref.wav", "--di", "di.wav"}) == 2, "no --region is usage (2)");
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:3"}) == 2, "a 3 s region is usage (2): the region is 5-30 s");
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:40"}) == 2, "a 40 s region is usage (2)");
    check(run({"ref.wav", "--di", "di.wav", "--region", "ten"}) == 2, "a malformed region is usage (2)");
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:10", "--bogus", "x"}) == 2, "an unknown option is usage (2)");
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:10", "--isolate", "wiener"}) == 2, "an unknown isolate mode is usage (2)");
    check(run({"a.wav", "b.wav", "--di", "di.wav", "--region", "0:10"}) == 2, "two references is usage (2)");
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:10", "--class", "kick"}) == 1, "kick is matched by tonematch-drum: failed (1)");
    unsetenv("SONORA_STEMS_MODEL");
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:10", "--isolate", "ml"}) == 1, "ml with no model installed fails (1), before reading a file");
    check(run({dir + "/nothing.wav", "--di", dir + "/nothing_di.wav", "--region", "0:10", "--isolate", "none"}) == 1, "a missing reference fails (1)");
}

void test_end_to_end(const std::string& dir) {
    // The reference: the DI through a chain; a different take of the same
    // synthetic player stands in for the operator's DI.
    const ChainProposal target = chain_of({step("saturator", {{"drive", 18.0}, {"shape", 1.0}, {"quality", 1.0}}),
                                          step("eq", {{"bell3_freq", 2500.0}, {"bell3_gain", 4.0}})});
    MonoBuffer ref;
    check(render_through(target, synth_di(12.0, 7, 1.3), ref), "render the reference");
    check(write_wav(dir + "/ref name.wav", ref) && write_wav(dir + "/di.wav", synth_di(9.0, 7, 1.3)), "write files");
    setenv("SONORA_DSP_QUICK", "1", 1);

    const std::string out = dir + "/report.json";
    check(run({dir + "/ref name.wav", "--region", "1:11", "--di", dir + "/di.wav", "--out", out}) == 0, "hpss run: exit 0");
    TonematchReport r;
    std::string err;
    check(parse_tonematch_report(slurp(out), r, err), "the report parses strictly: " + err);
    check(r.reference == "ref name.wav", "the reference's file name is echoed verbatim, directory dropped: '" + r.reference + "'");
    check(r.region_start_s == 1.0 && r.region_end_s == 11.0, "region echoed");
    check(r.isolate == IsolateMode::Hpss && r.cls == InstrumentClass::Guitar, "defaults: hpss, guitar");
    check(!r.captures_installed && r.message.rfind(kNoCapturesMessage, 0) == 0, "no captures installed, said so: " + r.message);
    check(r.budget == kSearchBudgetQuick && r.evaluations >= 1 && r.evaluations <= r.budget, "budget under SONORA_DSP_QUICK");
    bool amp = false;
    for (const auto& s : r.proposal.steps) amp = amp || s.plugin_id == "amp";
    check(!amp && r.proposal.steps.size() == 3, "no amp slot with no captures; pre-EQ, saturator, post-EQ");
    check(!r.proposal.residuals.empty(), "residuals reported");
    std::printf("  hpss run: %d evaluations, message '%s'\n", r.evaluations, r.message.c_str());

    // What follows checks exit codes, echoes and repeatability, none of which
    // needs a long search: the seed and one generation.
    setenv("SONORA_TEST_SEARCH_BUDGET", "13", 1);

    // stdout is the default report sink; a missing --out must not fail.
    // An honest failure is a result: a wavefolded reference still exits 0.
    MonoBuffer folded = ref;
    for (float& x : folded.samples) x = static_cast<float>(std::sin(9.0 * double(x)));
    check(write_wav(dir + "/folded.wav", folded), "write folded");
    check(run({dir + "/folded.wav", "--region", "1:11", "--di", dir + "/di.wav", "--isolate", "none", "--out", dir + "/folded.json"}) == 0,
          "a target out of reach still exits 0");
    TonematchReport f;
    check(parse_tonematch_report(slurp(dir + "/folded.json"), f, err), "folded report parses: " + err);
    check(f.isolate == IsolateMode::None, "isolate none echoed");

    // Cancel: 130 and no report.
    g_cancel = true;
    std::remove((dir + "/cancelled.json").c_str());
    check(run({dir + "/ref name.wav", "--region", "1:11", "--di", dir + "/di.wav", "--isolate", "none", "--out", dir + "/cancelled.json"}) == 130,
          "a cancel exits 130");
    check(slurp(dir + "/cancelled.json").empty(), "no report on cancel");
    g_cancel = false;
    // Short files.
    check(run({dir + "/ref name.wav", "--region", "10:20", "--di", dir + "/di.wav", "--isolate", "none"}) == 1, "a region past the file's end fails (1)");
    MonoBuffer tiny = synth_di(1.0);
    check(write_wav(dir + "/tiny.wav", tiny), "write tiny");
    check(run({dir + "/ref name.wav", "--region", "1:11", "--di", dir + "/tiny.wav", "--isolate", "none"}) == 1, "a DI under 2 s fails (1)");
}

// ADR-0310 §6: `--warm-start off` is the search without a predictor, `auto`
// with no model installed falls back to it and says why, in the report.
// Runs after test_end_to_end, on the files it wrote.
void test_warm_start_flag(const std::string& dir) {
    check(run({"ref.wav", "--di", "di.wav", "--region", "0:10", "--warm-start", "Bad Name"}) == 2,
          "a malformed --warm-start is usage (2)");
    unsetenv("SONORA_MODELS_MANIFEST");
    unsetenv("SONORA_MODELS_LOCAL_MANIFEST");
    const std::vector<std::string> common{dir + "/ref name.wav", "--region", "1:11", "--di", dir + "/di.wav",
                                          "--isolate", "none"};
    auto with = [&](const std::string& out, std::vector<std::string> extra) {
        std::vector<std::string> a = common;
        a.insert(a.end(), extra.begin(), extra.end());
        a.insert(a.end(), {"--out", out});
        return a;
    };
    std::string err;
    TonematchReport off, none, plain;
    check(run(with(dir + "/wo.json", {"--warm-start", "off"})) == 0, "--warm-start off: exit 0");
    check(run(with(dir + "/wa.json", {"--warm-start", "auto"})) == 0, "--warm-start auto, no model: exit 0");
    check(run(with(dir + "/wp.json", {})) == 0, "no flag: exit 0");
    check(parse_tonematch_report(slurp(dir + "/wo.json"), off, err), "off report parses: " + err);
    check(parse_tonematch_report(slurp(dir + "/wa.json"), none, err), "auto report parses: " + err);
    check(parse_tonematch_report(slurp(dir + "/wp.json"), plain, err), "default report parses: " + err);
    check(off.warm_start && off.warm_start->outcome.reason == "off" && !off.warm_start->outcome.used, "off is reported");
    check(none.warm_start && !none.warm_start->outcome.used && !none.warm_start->outcome.reason.empty(),
          "a fallback is reported with its reason: " + (none.warm_start ? none.warm_start->outcome.reason : "(no field)"));
    check(plain.warm_start.has_value(), "the default is auto and the field is there");
    auto same_chain = [](const TonematchReport& a, const TonematchReport& b) {
        if (a.evaluations != b.evaluations || a.proposal.steps.size() != b.proposal.steps.size()) return false;
        for (std::size_t i = 0; i < a.proposal.steps.size(); ++i) {
            const auto& x = a.proposal.steps[i].params;
            const auto& y = b.proposal.steps[i].params;
            if (x.size() != y.size()) return false;
            for (std::size_t j = 0; j < x.size(); ++j)
                if (x[j].id != y[j].id || x[j].value != y[j].value) return false;
        }
        return true;
    };
    check(same_chain(off, none) && same_chain(off, plain), "off, a failed auto and the default find the same chain");
}

}  // namespace

int main() {
    const std::string dir = scratch_dir("command");
    test_refusals(dir);
    test_end_to_end(dir);
    test_warm_start_flag(dir);
    if (failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", failures());
        return 1;
    }
    std::puts("tonematch command: all checks passed");
    return 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match trainer contract (ADR-0323 §5-§6): progress lines are
// single-line JSON that round-trip and refuse a wrong schema or a step past
// the total; the report round-trips and refuses a tier beyond the mode's
// ceiling, a kept network that does not beat the chain, and a model path
// outside assets/tonematch.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "sonora/analyze/tonematch_neural.h"
#include "sonora/analyze/tonematch_neural_fakes.h"

namespace {

using namespace sonora::analyze;
namespace tm = sonora::tonematch;

int failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

bool mentions(const std::vector<std::string>& r, const std::string& what) {
    for (const std::string& s : r)
        if (s.find(what) != std::string::npos) return true;
    return false;
}

void test_progress() {
    const std::vector<std::string> lines = fakes::fake_trainer_lines(3);
    CHECK(lines.size() == 12);
    FitPhase last = FitPhase::Baseline;
    for (const std::string& l : lines) {
        CHECK(!l.empty());
        CHECK(l.find('\n') == std::string::npos);
        TrainerProgress p;
        CHECK(parse_progress_line(l, p).empty());
        CHECK(static_cast<int>(p.phase) >= static_cast<int>(last));  // phases never go back
        last = p.phase;
        CHECK(format_progress_line(p) == l);
        CHECK(p.has_loss == (p.phase != FitPhase::Baseline));
    }
    CHECK(last == FitPhase::Verifying);

    TrainerProgress p;
    CHECK(mentions(parse_progress_line(R"({"schema": "other/1"})", p), "unknown schema"));
    CHECK(mentions(parse_progress_line(
                       R"({"schema": "sonora.tonematch.progress/1", "phase": "fitting", "step": 9,)"
                       R"( "total_steps": 4, "eta_s": 1.0, "scores": {}, "beats_baseline": false})",
                       p),
                   "step outside"));
    CHECK(mentions(parse_progress_line(
                       R"({"schema": "sonora.tonematch.progress/1", "phase": "dreaming", "step": 1,)"
                       R"( "total_steps": 4, "eta_s": 1.0, "scores": {}, "beats_baseline": false})",
                       p),
                   "unknown phase"));
    CHECK(mentions(parse_progress_line("not json", p), "not valid JSON"));
}

void test_report() {
    for (tm::Mode m : {tm::Mode::Capture, tm::Mode::Isolated, tm::Mode::Mix}) {
        const TonematchNeuralReport r = fakes::fake_neural_report(m);
        const std::string text = format_neural_report(r);
        TonematchNeuralReport back;
        CHECK(parse_neural_report(text, back).empty());
        CHECK(format_neural_report(back) == text);
        CHECK(back.model == r.model);
        CHECK(back.features.size() == r.features.size());
    }

    // The chain kept, no network at all: still a valid report.
    TonematchNeuralReport chain = fakes::fake_neural_report();
    chain.kept = Kept::Chain;
    chain.has_model = false;
    chain.tier = tm::Tier::NotReached;
    chain.stop = FitStop::Budget;
    TonematchNeuralReport back;
    CHECK(parse_neural_report(format_neural_report(chain), back).empty());
    CHECK(!back.has_model && back.kept == Kept::Chain);

    TonematchNeuralReport worse = fakes::fake_neural_report();
    worse.neural_score = 0.9f;
    CHECK(mentions(parse_neural_report(format_neural_report(worse), back), "beats the baseline"));

    TonematchNeuralReport over = fakes::fake_neural_report(tm::Mode::Mix);
    over.tier = tm::Tier::Exact;
    CHECK(mentions(parse_neural_report(format_neural_report(over), back), "beyond mode mix"));

    TonematchNeuralReport escape = fakes::fake_neural_report();
    escape.model.relative_path = "/home/someone/x.nam";
    CHECK(mentions(parse_neural_report(format_neural_report(escape), back), "model path"));

    TonematchNeuralReport silent = fakes::fake_neural_report();
    silent.features[1].reason.clear();
    CHECK(mentions(parse_neural_report(format_neural_report(silent), back), "without a reason"));

    CHECK(mentions(parse_neural_report(R"({"schema": 2})", back), "unsupported schema"));
}

}  // namespace

int main() {
    test_progress();
    test_report();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::puts("tonematch neural contract: ok");
    return EXIT_SUCCESS;
}

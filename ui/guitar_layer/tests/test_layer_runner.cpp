// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analyser's command lines (ADR-0381 §4) and the fake runner's contract:
// one outcome per run, cancel answers Cancelled. The child process itself is
// the platform's, tested there.
#include <vector>

#include "layer_test_support.h"
#include "sonora/ui_guitar_layer/layer_process_runner.h"

using namespace sonora;
using namespace sonora::ui_guitar_layer;

namespace {

int analyze_line() {
    AnalyzeRequest r{"12", "Gtr Bus", 0.55};
    const std::vector<std::string> want{"guitar-layer", "analyze", "/tmp/b.wav", "--source", "Gtr Bus", "--strip",
                                        "12", "--threshold", "0.550", "--out", "/tmp/o.json"};
    CHECK(analyze_args(r, "/tmp/b.wav", "/tmp/o.json") == want);
    return 0;
}

int render_line() {
    RenderRequest r{"12", "{}", ""};
    std::vector<std::string> want{"guitar-layer", "render", "/tmp/b.wav", "--analysis", "/tmp/i.json",
                                  "--session",    "/s",     "--out",      "/tmp/o.json"};
    CHECK(render_args(r, "/tmp/b.wav", "/tmp/i.json", "/s", "/tmp/o.json") == want);
    r.reference_path = "/refs/r.wav";
    want.insert(want.end() - 2, {"--reference", "/refs/r.wav"});
    CHECK(render_args(r, "/tmp/b.wav", "/tmp/i.json", "/s", "/tmp/o.json") == want);
    return 0;
}

int fake_runs_and_cancels() {
    FakeLayerRunner f;
    f.polls = 2;
    f.outcomes.push_back(test::document(api::testing::fake_layer_analysis()));
    std::string err;
    CHECK(f.start_analyze({"12", "Gtr Bus", 0.6}, err));
    LayerProgress p;
    LayerOutcome o;
    CHECK(!f.poll(p, o));
    CHECK(f.poll(p, o) && o.kind == LayerOutcome::Kind::Document);
    CHECK(f.start_render({"12", "{}", ""}, err));
    f.cancel();
    CHECK(f.poll(p, o) && o.kind == LayerOutcome::Kind::Cancelled);
    return 0;
}

int missing_analyser_is_said() {
    std::string why;
    CHECK(make_layer_process_runner(nullptr, {}, "/no/such/sonora-analyze", why) == nullptr);
    CHECK(why.find("was not found") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += analyze_line();
    failed += render_line();
    failed += fake_runs_and_cancels();
    failed += missing_analyser_is_said();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}

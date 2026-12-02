// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2 off (validation D16): running the drum analysis
// leaves no state behind; the v1 report written after it is byte for byte
// the one written without it, and has no "phase2" key.
#include "phase2_harness.h"
#include "sync_scenes.h"

using namespace phase2_test;

namespace {

std::string report_text(sync_test::Run& r) {
    std::string text, error;
    CHECK(sonora::analyze::sync_report_to_json(r.report, text, error));
    return text;
}

void d16() {
    std::printf("D16: Phase 2 off, the v1 report unchanged\n");
    sync_test::Scene sc = sync_test::make_scene(120.0, 16);
    auto bass = sync_test::render_notes(sync_test::Material::bass, sync_test::bassline(sc.beats, 5), sync_test::scene_seconds(), 5);
    auto make = [&] {
        sync_test::Renderer r;
        r.add("kit", sc.ref);
        r.add("bass", bass);
        return r;
    };
    sync_test::Renderer r1 = make();
    sync_test::Run before = sync_test::run(r1, sync_test::tight());
    // The analysis in between, on the same audio.
    DrumTrackInput kit;
    kit.id = 1;
    kit.name = "kit";
    kit.audio = sc.ref;
    (void)analyse({kit});
    sync_test::Renderer r2 = make();
    sync_test::Run after = sync_test::run(r2, sync_test::tight());
    CHECK(before.ok && after.ok);
    const std::string a = report_text(before), b = report_text(after);
    CHECK(a == b);
    CHECK(!before.report.has_phase2);
    CHECK(a.find("\"phase2\"") == std::string::npos);
}

}  // namespace

int main() {
    d16();
    return sync_test::finish("analyze_synctracks_phase2_guard");
}

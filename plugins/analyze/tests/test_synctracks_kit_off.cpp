// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2 off (validation D16; design 18.7): with "Align
// drums" off, a kit list and an analysis handed in change nothing: the
// report is the same byte for byte as v1's, and the kit stage never ran.
// A short scene, so it stays in the quick suite.
#include <cstdio>
#include <initializer_list>
#include <string>

#include "sync_scenes.h"
#include "synctracks/phase2/kit_stage.h"

using namespace sync_test;

namespace {

std::string json_of(const Run& r) {
    std::string out, error;
    if (!sync_report_to_json(r.report, out, error)) std::printf("    json: %s\n", error.c_str());
    return out;
}

void d16() {
    std::printf("D16: Phase 2 off leaves the report byte for byte\n");
    const Scene sc = make_scene(120.0, 16);
    Notes notes = sc.kit.kick;
    sync_synth::jitter(notes, 10.0, 25.0, 161);
    std::vector<float> b = silence(sc.seconds);
    sync_synth::bass(b, notes, true, 162);
    Renderer r;
    r.add("kit", sc.ref);
    r.add("bass", b);
    for (const SyncSettings& base : {SyncSettings{}, tight()}) {
        const Run v1 = run(r, base);
        SyncSettings off = base;
        off.kit.align = false;
        off.kit.preset = KitPreset::tight;
        off.kit.kit_ids = {1};
        bool called = false;
        off.kit.analyse = [&called](const UnitSpec&, const Members&, const std::vector<Onset>&, KitInput&, std::string&) {
            called = true;
            return false;
        };
        const Run p2off = run(r, off);
        CHECK(v1.ok && p2off.ok);
        CHECK(!called);
        CHECK(!p2off.diag.kit.ran && p2off.diag.kit.refusal.empty());
        const std::string a = json_of(v1), c = json_of(p2off);
        CHECK(!a.empty() && a == c);
        std::printf("    %zu bytes, %s\n", a.size(), a == c ? "identical" : "DIFFERENT");
    }
}

}  // namespace

int main() {
    d16();
    return finish("analyze_synctracks_kit_off");
}

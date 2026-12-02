// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks Phase 2, run-over kicks (validation D8 detection; design
// 18.6). Resolution at Minimal is the planner's (test_synctracks_kit_*).
//
// runover(12, 3, 45 ms) on a plain backbeat would not be "rushed" by 18.6's
// own rule (G is two beats, the margin 0.12 G = 131 ms), so the bar carries
// the common variation of a kick on the last sixteenth of beat 2: the rushed
// kick then comes 45 ms early after a kick one sixteenth before it, on its
// ring, which is what the scenario describes.
#include "phase2_harness.h"
#include "synctracks/phase2/drum_runover.h"

using namespace phase2_test;

namespace {

void d8() {
    std::printf("D8: a rushed kick on the ring at bar 12 beat 3; a split unison at bar 20 beat 2\n");
    Song s = backbeat(steady_beats(110.0), 32);
    s.notes.push_back({kKick, 11 * 4 + 1.75, 0.0, 0.9});
    s.notes.push_back({kKick, 19 * 4 + 1.0, 0.0, 1.0});  // with the snare on beat 2 ...
    human(s, 8.0, 2.0, 808);
    runover(s, 12, 3, 45.0);
    for (auto& n : s.notes)  // ... 20 ms before it
        if (n.drum == kKick && std::fabs(n.pos - (19 * 4 + 1.0)) < 1e-9) {
            for (const auto& m : s.notes)
                if (m.drum == kSnare && std::fabs(m.pos - n.pos) < 1e-9) n.time = m.time - std::round(0.020 * kRate);
        }
    const DrumAnalysis a = analyse_song(s, 8);
    bool rushed = false, unison = false;
    for (const RunOver& r : a.runovers) {
        std::printf("    %s at bar %d beat %.2f: I %.1f ms, G %.1f ms, on_body %d, too_close %d\n", runover_kind_name(r.kind),
                    r.bar, r.beat, r.interval_ms, r.grid_ms, int(r.on_body), int(r.too_close));
        if (r.kind == RunOverKind::rushed && r.bar == 12 && std::fabs(r.beat - 3.0) < 0.01) {
            rushed = true;
            CHECK(r.on_body);
            CHECK(!r.too_close);
        }
        if (r.kind == RunOverKind::on_snare && r.bar == 20 && std::fabs(r.beat - 2.0) < 0.01) unison = true;
    }
    CHECK(rushed);
    CHECK(unison);
    CHECK(a.runovers.size() == 2);
}

// The level test alone: a hit on a ringing tail is on the body, one in silence is not.
void body_level() {
    std::printf("on the body: the level before against after\n");
    std::vector<float> x(48000, 0.0f);
    for (int i = 0; i < 48000; ++i) x[std::size_t(i)] = float((i >= 24000 ? 1.0 : 0.0) * std::sin(0.01 * i));
    CHECK(!lands_on_body(x, 24000.0, kRate));
    for (int i = 0; i < 24000; ++i) x[std::size_t(i)] = float(0.6 * std::sin(0.013 * i));
    CHECK(lands_on_body(x, 24000.0, kRate));
}

}  // namespace

int main() {
    body_level();
    d8();
    return sync_test::finish("analyze_synctracks_phase2_runover");
}

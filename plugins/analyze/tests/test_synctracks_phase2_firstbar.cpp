// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bar 1 of the Phase 2 analysis (first_bar, design 18.2) on the drummer's
// note times, no audio: quick. Regression for validation D1, s = 15 ms,
// seed 20: beats 2 and 3 scattered +23.7 ms and -27.9 ms are 51.6 ms apart,
// past the 50 ms step reach, so stepping hit to hit rejected beats 0 to 2
// and bar 1 fell three beats late (grid error 1637 ms, nightly 2026-12).
#include "phase2_harness.h"
#include "synctracks/phase2/drum_beats.h"

using namespace phase2_test;

namespace {

const double kPeriod = 60.0 * kRate / 110.0;

// The backbone (kick and snare) of a humanised steady 110 bpm backbeat.
std::vector<DrumHit> backbone_of(const Song& s) {
    std::vector<DrumHit> hits;
    for (const DrumNote& n : s.notes) {
        if (n.drum != kKick && n.drum != kSnare) continue;
        DrumHit h;
        h.t = n.time;
        h.amp = 1.0;
        h.role = n.drum == kKick ? DrumRole::kick : DrumRole::snare;
        hits.push_back(h);
    }
    std::sort(hits.begin(), hits.end(), [](const DrumHit& a, const DrumHit& b) { return a.t < b.t; });
    return hits;
}

Song steady(double s_ms, std::uint64_t seed) {
    Song s = backbeat(steady_beats(110.0), 32);
    human(s, s_ms, 2.0, seed * 101);  // the seeding of validation D1
    return s;
}

double beat0(const std::vector<DrumHit>& hits) { return hits.front().t; }

void seed20() {
    std::printf("D1 seed 20, s 15 ms: bar 1 on beat 0\n");
    const auto hits = backbone_of(steady(15.0, 20));
    const double b1 = first_bar(hits, kPeriod, kRate);
    std::printf("    bar 1 %.2f ms from beat 0\n", 1000.0 * (b1 - beat0(hits)) / kRate);
    CHECK(b1 == beat0(hits));
}

void many_seeds() {
    for (double s_ms : {8.0, 15.0}) {
        int late = 0;
        for (std::uint64_t seed = 1; seed <= 400; ++seed) {
            const auto hits = backbone_of(steady(s_ms, seed));
            if (first_bar(hits, kPeriod, kRate) != beat0(hits)) ++late;
        }
        std::printf("s %.0f ms: bar 1 late in %d of 400 seeds\n", s_ms, late);
        CHECK(late == 0);
    }
}

// A pickup a sixteenth or an eighth before the downbeat is off the pulse.
void pickups() {
    for (double before : {0.25, 0.5}) {
        auto hits = backbone_of(steady(8.0, 3));
        const double down = beat0(hits);
        DrumHit p = hits.front();
        p.t = down - before * kPeriod;
        hits.insert(hits.begin(), p);
        const double b1 = first_bar(hits, kPeriod, kRate);
        std::printf("pickup %.2f beat early: bar 1 %.2f ms from the downbeat\n", before, 1000.0 * (b1 - down) / kRate);
        CHECK(b1 == down);
    }
}

}  // namespace

int main() {
    seed20();
    many_seeds();
    pickups();
    return sync_test::finish("analyze_synctracks_phase2_firstbar");
}

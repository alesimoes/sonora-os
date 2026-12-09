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

Song steady(double s_ms, std::uint64_t seed, double bpm = 110.0, bool syncopated = false) {
    Song s = backbeat(steady_beats(bpm), 32);
    if (syncopated)  // a kick on the "and" of 2: eighths in the backbone
        for (int bar = 0; bar < 32; ++bar) s.notes.push_back({kKick, bar * 4 + 1.5, 0.0, 1.0});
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

// Song `s` with one extra backbone hit `before` beats ahead of its downbeat:
// bar 1 must stay on the downbeat.
void stray_before(const char* what, const Song& s, double bpm, double before) {
    auto hits = backbone_of(s);
    const double period = 60.0 * kRate / bpm, down = beat0(hits);
    DrumHit p = hits.front();
    p.t = std::round(down - before * period);
    hits.insert(hits.begin(), p);
    const double b1 = first_bar(hits, period, kRate);
    std::printf("%s: bar 1 %.2f ms from the downbeat\n", what, 1000.0 * (b1 - down) / kRate);
    CHECK(b1 == down);
}

void pickups() {
    stray_before("sixteenth pickup", steady(8.0, 3), 110.0, 0.25);
    stray_before("eighth pickup", steady(8.0, 3), 110.0, 0.5);
    // A loose stroke, then a beat of rest (snare on 3, rest on 4, kick on 1):
    // one missed beat is allowed, but never the one right after the candidate.
    stray_before("loose stroke 2 beats early, s 8", steady(8.0, 3), 110.0, 2.0);
    stray_before("loose stroke 2 beats early, s 15", steady(15.0, 20), 110.0, 2.0);
    stray_before("loose off-beat stroke, then a rest", steady(8.0, 3), 110.0, 1.5);
    stray_before("eighth pickup, syncopated kick", steady(8.0, 3, 110.0, true), 110.0, 0.5);
    stray_before("eighth pickup, syncopated kick, s 15", steady(15.0, 7, 110.0, true), 110.0, 0.5);
}

// Fast songs: a sixteenth pickup is 75 to 83 ms ahead, inside the reach of
// a scattered first beat.
void fast_pickups() {
    for (double bpm : {180.0, 200.0}) {
        const double period = 60.0 * kRate / bpm;
        int early = 0;
        for (std::uint64_t seed = 1; seed <= 400; ++seed) {
            auto hits = backbone_of(steady(8.0, seed, bpm));
            const double down = beat0(hits);
            DrumHit p = hits.front();
            p.t = std::round(down - 0.25 * period);
            hits.insert(hits.begin(), p);
            if (first_bar(hits, period, kRate) != down) ++early;
        }
        std::printf("%.0f bpm, s 8 ms, sixteenth pickup: bar 1 off in %d of 400 seeds\n", bpm, early);
        CHECK(early == 0);
    }
}

}  // namespace

int main() {
    seed20();
    many_seeds();
    pickups();
    fast_pickups();
    return sync_test::finish("analyze_synctracks_phase2_firstbar");
}

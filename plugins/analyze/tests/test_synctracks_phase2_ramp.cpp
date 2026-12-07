// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window cut's ramp refinement (ADR-0353 "Window price") on synthetic,
// noiseless beats. Blocks of 8 bars, each at its own tempo with a small
// change half way: too small for the full price 4 s^2 ln M (it gains about
// 9 s^2 of 18 s^2), enough for the quarter price (4.6 s^2). So a small
// change shows as a window only where the second pass cut freely: inside a
// ramp, never in its end windows.
#include <cstdio>
#include <vector>

#include "sync_harness.h"
#include "synctracks/phase2/drum_windows.h"

using namespace sonora::analyze::synctracks::phase2;

namespace {

constexpr double kScatter = 400.0;     // frames
constexpr double kPeriod = 26000.0;    // frames per beat
constexpr double kSmallStep = 92.0;    // frames per beat, half way through a block
constexpr int kBlockBeats = 32;

void add_beat(std::vector<BeatEvidence>& out, double& t, double period, double weight) {
    BeatEvidence b;
    b.k = int(out.size());
    b.rough = b.y = t;
    b.weight = weight;
    out.push_back(b);
    t += period;
}

// Appends blocks at the frame `t`. `levels[i]`: block i's mean period
// relative to kPeriod; `falls`: the small change shortens the period (else
// lengthens it).
void add_blocks(std::vector<BeatEvidence>& out, double& t, const std::vector<double>& levels, bool falls) {
    for (int k = 0; k < int(levels.size()) * kBlockBeats; ++k) {
        const double half = (k % kBlockBeats < kBlockBeats / 2 ? 0.5 : -0.5) * kSmallStep;
        add_beat(out, t, kPeriod + levels[std::size_t(k / kBlockBeats)] + (falls ? half : -half), 1.0);
    }
}

// Four silent bars.
void add_break(std::vector<BeatEvidence>& out, double& t) {
    for (int k = 0; k < 16; ++k) add_beat(out, t, kPeriod, 0.0);
}

std::vector<int> knots_of(const std::vector<BeatEvidence>& beats) {
    const WindowCut cut = cut_windows(beats, 4, kScatter);
    std::printf("    knots:");
    for (int k : cut.knots) std::printf(" %d", k);
    std::printf("\n");
    CHECK(cut.is_break.size() + 1 == cut.knots.size());
    return cut.knots;
}

std::vector<int> knots_of(const std::vector<double>& levels, bool falls) {
    std::vector<BeatEvidence> beats;
    double t = 0.0;
    add_blocks(beats, t, levels, falls);
    return knots_of(beats);
}

bool has_knot(const std::vector<int>& knots, int k) {
    for (int q : knots)
        if (q == k) return true;
    return false;
}

// No bar line strictly between beats `from` and `to`.
bool unsplit(const std::vector<int>& knots, int from, int to) {
    for (int k : knots)
        if (k > from && k < to) return false;
    return true;
}

// Three monotone blocks: the middle one is cut at its small change; the end
// windows keep 3/4 of their 8 bars as one window although each holds the
// same change.
void ramp_is_refined(const std::vector<double>& levels, bool falls) {
    const std::vector<int> knots = knots_of(levels, falls);
    CHECK(knots.size() > 4);  // more than the 3 windows of the full price
    CHECK(has_knot(knots, 48));
    CHECK(unsplit(knots, 0, 24));
    CHECK(unsplit(knots, 72, 95));
}

// Up, up, down, down: both sides are refined, the turning block (beats 64 to
// 96, a small change at 80) keeps its middle half as one window.
void turning_window_keeps_its_middle() {
    const std::vector<int> knots = knots_of({0.0, -400.0, -800.0, -400.0, 0.0}, true);
    CHECK(has_knot(knots, 48) && has_knot(knots, 112));
    CHECK(unsplit(knots, 72, 88));
    CHECK(unsplit(knots, 0, 24));
    CHECK(unsplit(knots, 136, 159));
}

// A break splits the song into stretches judged on their own beats only: a
// part at another tempo (here 2000 frames per beat slower) on the far side
// must not stop the ramp from being refined.
void ramp_before_an_outro_is_refined() {
    std::vector<BeatEvidence> beats;
    double t = 0.0;
    add_blocks(beats, t, {0.0, -400.0, -800.0}, true);
    add_break(beats, t);
    add_blocks(beats, t, {2000.0}, true);
    const std::vector<int> knots = knots_of(beats);
    CHECK(has_knot(knots, 48));
    CHECK(has_knot(knots, 96) && has_knot(knots, 112));
    CHECK(unsplit(knots, 112, 143));
}

void ramp_after_an_intro_is_refined() {
    std::vector<BeatEvidence> beats;
    double t = 0.0;
    add_blocks(beats, t, {2000.0}, true);
    add_break(beats, t);
    add_blocks(beats, t, {0.0, -400.0, -800.0}, true);
    const std::vector<int> knots = knots_of(beats);
    CHECK(has_knot(knots, 32) && has_knot(knots, 48));
    CHECK(has_knot(knots, 96));
    CHECK(unsplit(knots, 0, 32));
}

}  // namespace

int main() {
    std::printf("monotone run of 3 windows, speeding up\n");
    ramp_is_refined({0.0, -400.0, -800.0}, true);
    std::printf("monotone run of 3 windows, slowing down\n");
    ramp_is_refined({0.0, 400.0, 800.0}, false);

    std::printf("a rise then a fall: the turning window\n");
    turning_window_keeps_its_middle();

    std::printf("a ramp, a break, an outro at another tempo\n");
    ramp_before_an_outro_is_refined();
    std::printf("an intro at another tempo, a break, a ramp\n");
    ramp_after_an_intro_is_refined();

    std::printf("a step: 2 windows, left alone\n");
    CHECK((knots_of({0.0, -800.0}, true) == std::vector<int>{0, 32, 63}));

    std::printf("3 windows, faster then slower: left alone\n");
    CHECK((knots_of({0.0, -800.0, -200.0}, true) == std::vector<int>{0, 32, 64, 95}));

    return sync_test::finish("analyze_synctracks_phase2_ramp");
}

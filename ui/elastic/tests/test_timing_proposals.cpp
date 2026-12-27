// SPDX-License-Identifier: GPL-3.0-or-later
//
// Following a take: only the hits that are off are proposed, a doubled hit is
// never accepted for the operator, and what is not moved stays to the frame.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/ui_elastic/timing_proposals.h"

using namespace sonora;
using namespace sonora::ui;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

using Markers = std::vector<api::WarpMarker>;
const FollowSettings kSettings{480, 3840, 100};  // 10 ms and 80 ms at 48 kHz

void only_the_off_hits_move() {
    // On time to 5 ms, 20 ms late, 30 ms early, and one with nothing near.
    const auto p = propose_moves({10240, 24960, 46560, 70000}, {10000, 24000, 48000}, 96000, kSettings);
    CHECK((p.kept == std::vector<std::int64_t>{10240}));
    CHECK((p.alone == std::vector<std::int64_t>{70000}));
    CHECK(p.moves.size() == 2);
    if (p.moves.size() != 2) return;
    CHECK(p.moves[0].from == 24960 && p.moves[0].to == 24000 && p.moves[0].accepted);
    CHECK(p.moves[1].from == 46560 && p.moves[1].to == 48000 && p.moves[1].accepted);

    Markers m;
    std::string why;
    CHECK(warp_markers_of(p, m, why));
    CHECK((m == Markers{{10240, 10240}, {24960, 24000}, {46560, 48000}, {70000, 70000}, {96000, 96000}}));
}

void a_rejected_move_stays() {
    auto p = propose_moves({24960, 46560}, {24000, 48000}, 96000, kSettings);
    CHECK(p.moves.size() == 2);
    if (p.moves.size() != 2) return;
    p.moves[1].accepted = false;
    Markers m;
    std::string why;
    CHECK(warp_markers_of(p, m, why));
    CHECK((m == Markers{{24960, 24000}, {46560, 46560}, {96000, 96000}}));
    p.moves[0].accepted = false;
    CHECK(!warp_markers_of(p, m, why) && m.empty() && why.find("no move") != std::string::npos);
}

void a_doubled_hit_is_the_operators() {
    // Two hits round one reference hit: the nearer follows, the other is
    // offered unticked, and ticking both is refused, not resolved.
    auto p = propose_moves({23000, 26880}, {24000}, 96000, kSettings);
    CHECK(p.moves.size() == 2);
    if (p.moves.size() != 2) return;
    CHECK(p.moves[0].accepted && !p.moves[0].doubled);
    CHECK(!p.moves[1].accepted && p.moves[1].doubled);
    Markers m;
    std::string why;
    CHECK(warp_markers_of(p, m, why));
    p.moves[1].accepted = true;
    CHECK(!warp_markers_of(p, m, why) && why.find("untick") != std::string::npos);
    // One of the two on time: the other is still the doubled one.
    p = propose_moves({24000, 26880}, {24000}, 96000, kSettings);
    CHECK(p.kept.size() == 1 && p.moves.size() == 1 && p.moves[0].doubled);
}

void strength_and_edges() {
    FollowSettings half = kSettings;
    half.strength = 50;
    auto p = propose_moves({24960}, {24000}, 96000, half);
    CHECK(p.moves.size() == 1 && p.moves[0].to == 24480);
    // A hit on the clip's start cannot move, nor can one be pushed out of it.
    p = propose_moves({0, 1000}, {-2000}, 96000, kSettings);
    CHECK(p.moves.empty() && p.alone.size() == 1);
    p = propose_moves({1000}, {}, 96000, kSettings);
    CHECK(p.moves.empty() && p.alone.size() == 1);
}

}  // namespace

int main() {
    only_the_off_hits_move();
    a_rejected_move_stays();
    a_doubled_hit_is_the_operators();
    strength_and_edges();
    if (failures == 0) std::printf("ui_elastic_proposals: all passed\n");
    return failures == 0 ? 0 : 1;
}

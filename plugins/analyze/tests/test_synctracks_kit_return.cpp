// SPDX-License-Identifier: GPL-3.0-or-later
//
// Return points of a moved kit's followers (ADR-0353 "Kit gestures" decision
// 8): a copy-flagged onset ends a moved piece at an unmoved gesture, and
// never starts a move.
#include <cstdio>

#include "sync_kit.h"
#include "synctracks/phase2/kit_return.h"

using namespace sync_kit;

namespace {

const std::int64_t kMoved = -std::int64_t(frames(25.0));

double second(int s) { return double(48000 * s); }

// A follower with a note every second: those at 3 s and 5 s are flagged.
struct Follower {
    Members audio{std::vector<float>(48000 * 8, 0.0f)};
    std::vector<Onset> all;
    std::vector<double> copies{second(3), second(5)};
    std::vector<Match> matches;
    std::vector<Piece> pieces;
    std::vector<JoinPlan> joins;
    std::vector<std::int64_t> slack;
    int asked = 0;

    explicit Follower(bool moved) {
        for (int s = 1; s <= 6; ++s) {
            all.push_back(onset_at(second(s)));
            all.back().foreign = s == 3 || s == 5;
        }
        Match m;
        m.at = second(2);
        matches.push_back(m);
        pieces.emplace_back();
        if (!moved) return;
        Piece p;
        p.onset = 1;
        p.start = second(2);
        p.shift = kMoved;
        p.m_hi = 1;
        pieces.push_back(p);
        JoinPlan j;
        CHECK(plan_join(audio, kRate, all[1], all[0], 0, kMoved, j));
        joins.push_back(j);
        slack.assign(2, 0);
    }

    void run(const std::vector<double>& still, std::int64_t control_shift = 0) {
        KitReturns r;
        r.attacks = still;
        r.control = [this, control_shift] {
            ++asked;
            SyncUnit u;
            if (control_shift != 0) u.segments.push_back(SyncSegment{0, control_shift, 1.0, 1});
            return u;
        };
        kit_return_points(audio, all, copies, matches, r, kRate, Gate{}, FollowerEdit{pieces, joins, slack});
    }
};

void returns() {
    std::printf("a moved follower returns on a copy-flagged onset at an unmoved kick\n");
    Follower f(true);
    f.run({second(3), second(5)});
    CHECK(f.pieces.size() == 3 && f.joins.size() == 2);
    if (f.pieces.size() != 3 || f.joins.size() != 2) return;
    CHECK(f.pieces[2].start == second(3) && f.pieces[2].shift == 0);
    CHECK(f.pieces[2].m_hi == f.pieces[2].m_lo);  // moves no note, counts none
    const SyncJoin& j = f.joins[1].join;
    const double end = double(j.at - j.crossfade / 2 + j.crossfade);
    CHECK(end <= f.all[2].start + double(kMoved) - frames(1.0));
    CHECK(j.crossfade >= std::int64_t(frames(5.0)));
}

void next_one_when_no_room() {
    std::printf("no room for the fade at the first: the next flagged onset takes the return\n");
    Follower f(true);
    f.all[1].end = f.all[2].start + double(kMoved) - frames(1.5);
    f.run({second(3), second(5)});
    CHECK(f.pieces.size() == 3 && f.pieces.back().start == second(5));
}

void never_starts_a_move() {
    std::printf("a copy-flagged onset never starts a move\n");
    Follower still(false);
    still.run({second(3), second(5)}, kMoved);
    CHECK(still.pieces.size() == 1 && still.joins.empty() && still.asked == 0);
}

void only_at_unmoved_kicks() {
    std::printf("no return away from an unmoved kick, nor on an unflagged onset\n");
    Follower away(true);
    away.run({second(3) + frames(8.0)});
    CHECK(away.pieces.size() == 2);
    Follower plain(true);
    plain.run({second(4)});
    CHECK(plain.pieces.size() == 2);
}

}  // namespace

int main() {
    returns();
    next_one_when_no_room();
    never_starts_a_move();
    only_at_unmoved_kicks();
    return finish("analyze_synctracks_kit_return");
}

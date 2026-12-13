// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track reorder by a name drag (ADR-0375 section 3): the drop the edit and mix
// windows send (EditController::move_tracks, as SessionModel::dropTracks
// calls it) past the first and the last row, with picked tracks that are not
// one run, and with hidden rows; one undo step each, the selection following
// the tracks it moved.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

struct Rig {
    ModelDocument doc{make_empty_session(5, 48000)};
    EditController c{doc};
    std::string why;
    std::vector<Id> ids;   // the tracks as they started, top first
    Rig() {
        c.set_viewport(1000, 700);
        ids = track_order(*doc.snapshot().edit);
    }
    std::vector<Id> now() const { return track_order(*doc.snapshot().edit); }
    std::vector<Id> in(std::initializer_list<int> order) const {
        std::vector<Id> out;
        for (const int i : order) out.push_back(ids[static_cast<std::size_t>(i)]);
        return out;
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
};

int test_past_the_first_and_last_row() {
    Rig r;
    CHECK(r.c.move_tracks({2}, -3, r.why));   // above the first row
    CHECK(r.now() == r.in({2, 0, 1, 3, 4}));
    CHECK(r.c.move_tracks({0}, 99, r.why));   // below the last row
    CHECK(r.now() == r.in({0, 1, 3, 4, 2}));
    CHECK(r.depth() == 2);
    CHECK(r.c.selected_tracks() == std::vector<int>{4});
    CHECK(r.c.undo(r.why));
    CHECK(r.now() == r.in({2, 0, 1, 3, 4}));
    return 0;
}

int test_picked_tracks_go_together_in_order() {
    Rig r;
    CHECK(r.c.move_tracks({3, 0}, 2, r.why));
    CHECK(r.now() == r.in({1, 0, 3, 2, 4}));
    CHECK(r.depth() == 1);
    std::vector<int> sel = r.c.selected_tracks();
    std::sort(sel.begin(), sel.end());
    CHECK(sel == (std::vector<int>{1, 2}));
    return 0;
}

int test_drop_onto_itself_is_no_step() {
    Rig r;
    CHECK(r.c.move_tracks({1}, 1, r.why));
    CHECK(r.c.move_tracks({1}, 2, r.why));   // just below itself: the same place
    CHECK(r.now() == r.ids && r.depth() == 0);
    return 0;
}

int test_refusal_names_the_track() {
    Rig r;
    CHECK(!r.c.move_tracks({7}, 0, r.why));
    CHECK(r.why.find("8") != std::string::npos && r.depth() == 0);
    CHECK(!r.c.move_tracks({}, 0, r.why));
    CHECK(r.depth() == 0);
    return 0;
}

// Row 1 hidden: the windows never offer it as a drop row, and a drag of the
// others moves it nowhere: it keeps its place among the tracks around it.
struct HideRow1 final : RowPolicy {
    bool active() const override { return true; }
    RowSpec row(int index, std::uint64_t) const override {
        RowSpec s;
        s.hidden = index == 1;
        return s;
    }
};

int test_hidden_track_stays_put() {
    Rig r;
    HideRow1 hide;
    r.c.set_row_policy(&hide);
    CHECK(r.c.move_tracks({0}, 3, r.why));
    CHECK(r.now() == r.in({1, 2, 0, 3, 4}));
    return 0;
}

}  // namespace

int main() {
    if (test_past_the_first_and_last_row() != 0) return 1;
    if (test_picked_tracks_go_together_in_order() != 0) return 1;
    if (test_drop_onto_itself_is_no_step() != 0) return 1;
    if (test_refusal_names_the_track() != 0) return 1;
    if (test_hidden_track_stays_put() != 0) return 1;
    std::printf("test_track_reorder_drag: ok\n");
    return 0;
}

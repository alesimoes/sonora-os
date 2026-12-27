// SPDX-License-Identifier: GPL-3.0-or-later
// The note map and its edits: in order, never two notes at once (ADR-0413 section 1).
#include <cmath>

#include "root_test_support.h"
#include "sonora/ui_root_notes/root_map.h"

using namespace sonora;
using namespace sonora::ui_root_notes;

namespace {

RootMap three() {
    RootMap m;
    m.set_found({{1000, 2000, 65.4, 0.9}, {2000, 3000, 82.4, 0.8}, {5000, 6000, 98.0, 0.3}});
    return m;
}

int found_notes_come_in_order() {
    RootMap m;
    m.set_found({{5000, 6000, 98.0, 1.0}, {1000, 2000, 65.4, 1.0}, {1500, 2500, 82.4, 1.0}, {7000, 8000, 900.0, 1.0}, {9000, 9000, 82.4, 1.0}});
    CHECK(m.notes().size() == 2);   // the overlap, the pitch out of range and the empty note are out
    CHECK(m.notes()[0].start == 1000 && m.notes()[1].start == 5000);
    CHECK(semitone_of(65.4) == -33 && semitone_of(82.4) == -29 && std::fabs(semitone_hz(-24) - 110.0) < 1e-9);
    return 0;
}

int mute_shift_delete() {
    RootMap m = three();
    CHECK(!m.toggle_mute() && !m.shift_selected(12) && !m.delete_selected());   // nothing selected
    m.select(0, false);
    m.select(2, true);
    CHECK(m.toggle_mute() && m.sounding() == 1);
    CHECK(m.toggle_mute() && m.sounding() == 3);
    CHECK(m.shift_selected(12));
    CHECK(std::fabs(m.notes()[0].hz - 130.8) < 1e-9 && m.notes()[0].edited);
    CHECK(!m.shift_selected(24));   // 98 -> 784 Hz is out: neither moves
    CHECK(std::fabs(m.notes()[0].hz - 130.8) < 1e-9);
    CHECK(m.delete_selected() && m.notes().size() == 1);
    return 0;
}

int edges_stop_at_the_neighbours() {
    RootMap m = three();
    CHECK(m.set_span(1, 500, 9000));
    CHECK(m.notes()[1].start == 2000 && m.notes()[1].end == 5000);
    CHECK(!m.set_span(1, 4000, 4000));
    CHECK(m.set_span(0, -50, 1500) && m.notes()[0].start == 0);
    return 0;
}

int a_note_is_added_in_a_hole() {
    RootMap m = three();
    CHECK(!m.add(1500, 1000, 82.4));   // inside a note
    CHECK(m.add(4000, 4000, 82.4));
    CHECK(m.notes().size() == 4 && m.notes()[2].start == 4000 && m.notes()[2].end == 5000 && m.notes()[2].selected);
    CHECK(!m.add(6500, 100, 20.0));
    CHECK(m.add(6500, 100, 41.2) && m.notes().back().end == 6600);
    return 0;
}

}  // namespace

int main() {
    return found_notes_come_in_order() + mute_shift_delete() + edges_stop_at_the_neighbours() + a_note_is_added_in_a_hole();
}

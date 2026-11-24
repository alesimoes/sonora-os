// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_chain_move.h"

#include <vector>

#include "sonora/model/operations.h"

namespace sonora::ui {

namespace {

// A free slot other than the two being swapped, or -1.
int stepping_stone(const InsertController& inserts, int strip, int a, int b) {
    for (const uint8_t s : inserts.free_slots(strip)) {
        if (s != a && s != b) return s;
    }
    return -1;
}

bool swap_slots(InsertController& inserts, int strip, int from, int to, std::string& why) {
    const int stone = stepping_stone(inserts, strip, from, to);
    if (stone < 0) {
        why = "all ten slots of " + inserts.strip_name(strip) +
              " are full; free one to reorder the chain";
        return false;
    }
    const model::Id mine = inserts.slot(strip, from).insert;
    const model::Id theirs = inserts.slot(strip, to).insert;
    const model::Id where = inserts.track_op_id(strip);
    std::vector<model::Member> steps;
    steps.push_back(model::MoveInsert{mine, where, static_cast<uint8_t>(stone)});
    steps.push_back(model::MoveInsert{theirs, where, static_cast<uint8_t>(from)});
    steps.push_back(model::MoveInsert{mine, where, static_cast<uint8_t>(to)});
    return inserts.submit(model::Compound{std::move(steps), "Move Insert"}, why);
}

}  // namespace

bool move_in_chain(InsertController& inserts, int strip, int slot, int delta, int& new_slot,
                   std::string& why) {
    const int to = slot + delta;
    if (!inserts.slot(strip, slot).present) {
        why = "slot " + slot_letter(slot) + " of " + inserts.strip_name(strip) +
              " is empty; there is no insert to move";
        return false;
    }
    if (to < 0 || to >= static_cast<int>(model::kInsertSlots)) {
        why = std::string("the insert is already ") + (delta < 0 ? "first" : "last") +
              " in the chain";
        return false;
    }
    const bool done = inserts.slot(strip, to).present
                          ? swap_slots(inserts, strip, slot, to, why)
                          : inserts.move(strip, slot, strip, to, why);
    if (done) new_slot = to;
    return done;
}

}  // namespace sonora::ui

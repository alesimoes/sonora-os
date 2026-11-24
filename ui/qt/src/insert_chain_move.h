// SPDX-License-Identifier: GPL-3.0-or-later
//
// Moving an insert one place along its strip's chain from the keyboard
// (the slot.move_up and slot.move_down commands). The chain runs in slot
// order, A first, so "up" is the slot above. A free neighbour is a plain
// move; an occupied one swaps the two, which the model can only do through
// a free slot as the stepping stone, so a strip with all ten slots full
// refuses with its reason rather than doing something else. One undo step.
// No Qt.
#pragma once

#include <string>

#include "insert_controller.h"

namespace sonora::ui {

// `delta` is -1 (earlier in the chain, up) or +1 (later, down). On success
// `new_slot` is where the insert now sits; on a refusal `why` is the text to
// hold and nothing changed.
bool move_in_chain(InsertController& inserts, int strip, int slot, int delta, int& new_slot,
                   std::string& why);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_migrations.h"

namespace sonora::model::detail {

// Nothing is filled in: the key is written only for an interface other than
// the clock master, so a track without it records from the master, the one
// device every older session knew. A file at 31 or lower that holds it is
// refused, as a reader of that version would.
bool v31_to_v32(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* tracks = root.find("tracks");
    for (std::size_t i = 0; tracks != nullptr && tracks->is_array() && i < tracks->items().size();
         ++i) {
        const json::Value& t = tracks->items()[i];
        if (t.is_object() && t.find("input_unit") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"input_unit\", which version 31 does not define";
            return false;
        }
    }
    return true;
}

}  // namespace sonora::model::detail

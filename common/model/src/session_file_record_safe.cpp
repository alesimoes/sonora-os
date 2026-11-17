// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_migrations.h"

namespace sonora::model::detail {

// Nothing is filled in: the key is written only on a safe track, so a track
// without it is not safe, which is what every older session meant. A file
// at 27 or lower that holds it is refused, as a reader of that version would.
bool v27_to_v28(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* tracks = root.find("tracks");
    for (std::size_t i = 0; tracks != nullptr && tracks->is_array() && i < tracks->items().size();
         ++i) {
        const json::Value& t = tracks->items()[i];
        if (t.is_object() && t.find("record_safe") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"record_safe\", which version 27 does not define";
            return false;
        }
    }
    return true;
}

}  // namespace sonora::model::detail

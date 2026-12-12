// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_migrations.h"

namespace sonora::model::detail {

// Nothing is filled in: "filters" is written only when a strip filter is
// not the default, and the default (both out) is what every older session
// played. A file at 34 or lower that holds it is refused, as a reader of
// that version would.
bool v34_to_v35(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* tracks = root.find("tracks");
    for (std::size_t i = 0; tracks != nullptr && tracks->is_array() && i < tracks->items().size();
         ++i) {
        const json::Value& t = tracks->items()[i];
        if (t.is_object() && t.find("filters") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"filters\", which version 34 does not define";
            return false;
        }
    }
    return true;
}

}  // namespace sonora::model::detail

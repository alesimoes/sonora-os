// SPDX-License-Identifier: GPL-3.0-or-later
//
// Overlapping groups in the session file (ADR-0287, format 31), kept out of
// session_file.cpp, which is over the size the code-structure rule allows.
#include <cstdint>
#include <set>

#include "session_migrations.h"

namespace sonora::model::detail {

// Nothing is filled in: a version 30 group list without overlap means the
// same at 31. A file at 30 or lower that names a track in two groups is
// refused, as a reader of that version would; a malformed list is left to
// the reader, which names the key.
bool v30_to_v31(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* list = root.is_object() ? root.find("groups") : nullptr;
    if (list == nullptr || !list->is_array()) return true;
    std::set<std::int64_t> taken;
    for (std::size_t i = 0; i < list->items().size(); ++i) {
        const json::Value& g = list->items()[i];
        const json::Value* members = g.is_object() ? g.find("members") : nullptr;
        if (members == nullptr || !members->is_array()) continue;
        std::set<std::int64_t> own;
        for (const json::Value& m : members->items()) {
            std::int64_t id = 0;
            if (!m.is_number() || !m.to_int64(id) || !own.insert(id).second) continue;
            if (!taken.insert(id).second) {
                error = "groups[" + std::to_string(i) + "]: track " + std::to_string(id) +
                        " is in two groups, which version 30 does not allow";
                return false;
            }
        }
    }
    return true;
}

bool v37_to_v38(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* list = root.is_object() ? root.find("buses") : nullptr;
    if (list == nullptr || !list->is_array()) return true;
    for (std::size_t i = 0; i < list->items().size(); ++i) {
        const json::Value& b = list->items()[i];
        if (b.is_object() && b.find("colour") != nullptr) {
            error = "buses[" + std::to_string(i) + "] has \"colour\", which version 37 does not define";
            return false;
        }
    }
    return true;
}

}  // namespace sonora::model::detail

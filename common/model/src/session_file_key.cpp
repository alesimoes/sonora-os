// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_migrations.h"

namespace sonora::model::detail {

// Nothing is filled in: the key is written only when the session has one, so
// a file without it has none, which is what every older session meant. A
// file at 28 or lower that holds it is refused, as a reader of that version
// would.
bool v28_to_v29(json::Value& root, std::vector<Repair>&, std::string& error) {
    if (root.is_object() && root.find("key") != nullptr) {
        error = "the session has \"key\", which version 28 does not define";
        return false;
    }
    return true;
}

}  // namespace sonora::model::detail

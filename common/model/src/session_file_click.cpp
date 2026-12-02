// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_migrations.h"

namespace sonora::model::detail {

// Nothing is filled in: "click" is written only when the strip is not the
// default, and the default is the click every older session had (0 dB, on
// the Master). A file at 32 or lower that holds it is refused, as a reader
// of that version would.
bool v32_to_v33(json::Value& root, std::vector<Repair>&, std::string& error) {
    if (root.find("click") != nullptr) {
        error = "the file has \"click\", which version 32 does not define";
        return false;
    }
    return true;
}

}  // namespace sonora::model::detail

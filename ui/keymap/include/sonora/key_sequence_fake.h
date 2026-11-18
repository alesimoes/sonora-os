// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The fake behind the ADR-0295 commands until the interface implements them:
// handlers that do nothing but record what they were asked, so a test can run
// a key sequence end to end (load, match, dispatch) with no window.

#include <string>
#include <vector>

#include "sonora/command.h"

namespace sonora::fake {

struct NavigationCall {
    std::string command;
    std::string argument;
};

// Installs marker.recall, edit.cursor_next_clip_boundary and
// edit.cursor_prev_clip_boundary on `registry`; each appends to `calls`, which
// must outlive the registry. Returns false if any id left the catalog.
inline bool install_navigation_commands(CommandRegistry& registry,
                                        std::vector<NavigationCall>& calls) {
    bool ok = true;
    for (const char* id : {"marker.recall", "edit.cursor_next_clip_boundary",
                           "edit.cursor_prev_clip_boundary"}) {
        const std::string name = id;
        ok = registry.install(name, [&calls, name](const CommandContext& ctx) {
                 calls.push_back({name, ctx.argument});
                 return true;
             }) && ok;
    }
    return ok;
}

}  // namespace sonora::fake

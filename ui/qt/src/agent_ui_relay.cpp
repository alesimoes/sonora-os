// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_ui_relay.h"

#include <utility>

#include "sonora/api/agent_ui_relay.h"

namespace sonora::ui {

std::function<void(const api::EngineEvent&)> interface_command_sink(RunInterfaceCommand run,
                                                                     Defer defer) {
    return [run = std::move(run), defer = std::move(defer)](const api::EngineEvent& e) {
        api::InterfaceCommand c;
        std::string why;
        // The wire already refused any other id; a stray event is dropped.
        if (!api::read_interface_command(e, c, why)) return;
        defer([run, c]() { run(c.command, c.target, c.argument); });
    };
}

}  // namespace sonora::ui

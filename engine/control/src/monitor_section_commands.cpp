// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/monitor_section_commands.h"

#include <string>

#include "sonora/command.h"
#include "sonora/session.h"

namespace sonora {

void install_monitor_section_commands(CommandRegistry& reg, Session& session) {
    reg.install("monitor.toggle_mute", [&session](const CommandContext&, std::string&) {
        session.monitor_section().set_mute(!session.monitor_section().mute());
        return true;
    });
    reg.install("monitor.toggle_dim", [&session](const CommandContext&, std::string&) {
        session.monitor_section().set_dim(!session.monitor_section().dim());
        return true;
    });
    reg.install("monitor.toggle_mono", [&session](const CommandContext&, std::string&) {
        session.monitor_section().set_mono(!session.monitor_section().mono());
        return true;
    });
    reg.install("monitor.toggle_low_latency", [&session](const CommandContext&, std::string&) {
        session.direct_monitor().set_on(!session.direct_monitor().on());
        return true;
    });
}

void reset_monitor_section(Session& session) {
    session.monitor_section().set_mute(false);
    session.monitor_section().set_dim(false);
    session.monitor_section().set_mono(false);
    session.direct_monitor().set_on(false);
}

}  // namespace sonora

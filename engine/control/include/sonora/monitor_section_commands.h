// SPDX-License-Identifier: GPL-3.0-or-later
//
// monitor.toggle_mute, monitor.toggle_dim, monitor.toggle_mono and
// monitor.toggle_low_latency (ADR-0394, protocol 133): what the operator
// hears, allowed at any time, a take included. Saved nowhere.
#pragma once

namespace sonora {

class CommandRegistry;
class Session;

// `session` outlives the registry's handlers.
void install_monitor_section_commands(CommandRegistry& reg, Session& session);
// All four off: a session never opens silent, dimmed or on another path.
void reset_monitor_section(Session& session);

}  // namespace sonora

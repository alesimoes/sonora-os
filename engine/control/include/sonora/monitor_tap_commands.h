// SPDX-License-Identifier: GPL-3.0-or-later
//
// loudness.monitor.source and loudness.monitor.reset (ADR-0354, protocol
// 120, api/loudness_monitor.h), handed to a MonitorTapFollower against the
// document of the moment.
#pragma once

#include <functional>

#include "sonora/model/model.h"

namespace sonora {

class CommandRegistry;
class MonitorTapFollower;

// `follower` and whatever `document` reads outlive the registry's handlers.
void install_monitor_tap_commands(CommandRegistry& reg, MonitorTapFollower& follower,
                                  std::function<model::Snapshot()> document);

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/monitor_tap_commands.h"

#include <string>
#include <utility>

#include "sonora/api/loudness_monitor.h"
#include "sonora/command.h"
#include "sonora/monitor_tap_follower.h"

namespace sonora {

void install_monitor_tap_commands(CommandRegistry& reg, MonitorTapFollower& follower,
                                  std::function<model::Snapshot()> document) {
    reg.install(api::kCommandLoudnessMonitorSource,
                [&follower, document = std::move(document)](const CommandContext& ctx,
                                                            std::string& why) {
                    api::SetLoudnessMonitorSource source;
                    if (!api::decode_monitor_source(ctx.argument, source, why)) return false;
                    return follower.select(source, document(), why);
                });
    reg.install(api::kCommandLoudnessMonitorReset,
                [&follower](const CommandContext& ctx, std::string& why) {
                    if (!ctx.argument.empty()) {
                        why = "loudness.monitor.reset takes no argument";
                        return false;
                    }
                    follower.reset();
                    return true;
                });
}

}  // namespace sonora

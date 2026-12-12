// SPDX-License-Identifier: GPL-3.0-or-later
//
// automation.clear_lane (target: the track row, argument: the lane's index in
// autolaneNames) and automation.clear_track (ADR-0372). No default key: the
// lane header's button and the Edit menu are the way in. A refusal is held
// as a notice, since the status line clears in 2.5 s.
#include <cstdlib>

#include "engine_adapter.h"
#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

void SessionModel::installAutomationClearCommands(CommandRegistry& /*local*/,
                                                  const InstallSimple& simple) {
    using Why = std::string;
    // The engine's transport as the command runs; the last tick's is tens of
    // milliseconds behind, which is enough to miss a Play that just started.
    const auto rolling = [this] {
        TransportSnapshot now;
        if (read_transport_ && read_transport_(now)) return now.state != TransportMode::Stopped;
        return overlay_.rolling;
    };
    const auto held = [this](bool ok, const Why& why) {
        if (!ok && !why.empty()) emit heldNotice(q(why));
        return ok;
    };
    simple("automation.clear_lane", [this, rolling, held](const CommandContext& ctx, Why& why) {
        char* end = nullptr;
        const long lane = std::strtol(ctx.argument.c_str(), &end, 10);
        if (ctx.argument.empty() || *end != '\0') {
            why = "automation.clear_lane needs the lane's index; nothing was cleared";
            return held(false, why);
        }
        return held(ctl_.clear_automation_lane(commandRow(ctx), static_cast<int>(lane), rolling(),
                                               why),
                    why);
    });
    simple("automation.clear_track", [this, rolling, held](const CommandContext& ctx, Why& why) {
        return held(ctl_.clear_automation_track(commandRow(ctx), rolling(), why), why);
    });
}

}  // namespace sonora::ui

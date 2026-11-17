// SPDX-License-Identifier: GPL-3.0-or-later
//
// engine.rate.switch (ADR-0270, protocol 92), on the control thread. The
// server checks what it owns (the argument, a take); moving the audio server
// and restarting the process are engine/app's (Options::switch_rate), since
// both are the process's, not the session's. Nothing here reaches
// Session::process().
#include <string>

#include "sonora/api/engine_rate.h"
#include "sonora/engine_control_server.h"
#include "sonora/session.h"

namespace sonora {

void EngineControlServer::install_rate_commands() {
    if (!opts_.switch_rate) return;
    registry_.install(
        api::kCommandSwitchRate, ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
            uint32_t rate = 0;
            if (!api::parse_switch_rate(ctx.argument, rate, why)) return false;
            // A restart ends the take mid-file; the operator stops first.
            if (session_.transport().state() == TransportState::Recording ||
                session_.recording_take() != 0 || session_.takes_closing() ||
                !held_records_.empty()) {
                why = "a take is recording; stop it before changing the sample rate";
                return false;
            }
            if (rate == session_.config().sample_rate) return true;
            return opts_.switch_rate(rate, why);
        }));
}

}  // namespace sonora

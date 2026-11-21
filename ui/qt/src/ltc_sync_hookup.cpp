// SPDX-License-Identifier: GPL-3.0-or-later
#include "ltc_sync_hookup.h"

#include <algorithm>

#include "control_adapter.h"

namespace sonora::ui {

void wire_ltc_sync(LtcSyncModel& model, ControlAdapter& engine) {
    const EngineInfo& info = engine.info();
    const bool implements = std::find(info.implemented_commands.begin(),
                                      info.implemented_commands.end(),
                                      api::kLtcSyncCommand) != info.implemented_commands.end();
    model.set_engine(implements, info.input_count, info.output_count);
    model.set_sender([&engine](const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return engine.send(api::kLtcSyncCommand, ctx);
    });
    engine.setLtcSink([&model](const api::EngineEvent& e) { model.on_event(e); });
}

}  // namespace sonora::ui

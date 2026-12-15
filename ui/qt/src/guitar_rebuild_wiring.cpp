// SPDX-License-Identifier: GPL-3.0-or-later
#include "guitar_rebuild_wiring.h"

#include <utility>

#include "control_adapter.h"
#include "guitar_rebuild_bounce.h"
#include "shell_model.h"
#include "sonora/api/mix_assist.h"
#include "sonora/ui_guitar_rebuild/rebuild_process_runner.h"

namespace sonora::ui {

namespace {

// Analyse renders the guitar bus offline through the bounce host (one host
// owns mix.bounce's replies and events), then runs sonora-analyze
// guitar-rebuild on it with --session, so the matched render lands in this
// session's Audio Files for Apply.
GuitarRebuildController::RunnerFactory runner_factory(const GuitarRebuildWiring& w) {
    if (!w.make_bus) return {};
    return [make_bus = w.make_bus, folder = w.engine_folder](std::string& why)
               -> std::unique_ptr<ui_guitar_rebuild::RebuildRunner> {
        auto bus = make_bus(why);
        if (!bus) return nullptr;
        return ui_guitar_rebuild::make_process_runner(std::make_unique<GuitarBusBounce>(std::move(bus)), folder,
                                                      std::string(), why);
    };
}

}  // namespace

std::unique_ptr<GuitarRebuildController> wire_guitar_rebuild(QQuickItem* root, InsertController& inserts,
                                                              ControlAdapter& engine, ShellModel& model,
                                                              GuitarRebuildWiring w) {
    GuitarRebuildController::Hooks hooks;
    hooks.session_folder = w.engine_folder;
    hooks.send = [&engine](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return engine.send(command, ctx);
    };
    hooks.recording = [&model] { return model.recording(); };
    hooks.undo_depth = std::move(w.undo_depth);
    hooks.undo = std::move(w.undo);
    auto controller = attach_guitar_rebuild(root, inserts, std::move(hooks), runner_factory(w));
    // Apply's reply is shared with the Mix Assistant, which asked first: each
    // sees every answer and ignores a seq that is not its own.
    auto previous = model.replyHook(api::kCommandApplyMixPlan);
    model.setReplyHook(api::kCommandApplyMixPlan, [previous, gr = controller.get()](const CommandOutcome& r) {
        if (previous) previous(r);
        gr->onApplyReply(r.seq, r.result == DispatchResult::Ok, r.message);
    });
    return controller;
}

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
// The tone library picker and the missing-model dialog, wired (tone_slots_hookup.h).
#include "tone_slots_hookup.h"

#include <QQmlContext>

#include <algorithm>
#include <utility>

#include "control_adapter.h"
#include "insert_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/plugin_files.h"

namespace sonora::ui {

namespace {

TrimFiles::Link file_link(ControlAdapter& engine, SessionModel& session) {
    TrimFiles::Link link;
    link.available = [&engine]() {
        const auto& caps = engine.info().capabilities;
        return std::find(caps.begin(), caps.end(), api::kCapabilityPluginFiles) != caps.end();
    };
    link.send = [&engine](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return engine.send(command, ctx);
    };
    link.hold = [&session](const std::string& text) { emit session.heldNotice(QString::fromStdString(text)); };
    return link;
}

}  // namespace

std::unique_ptr<ToneSlots> wire_tone_slots(
    ControlAdapter& engine, ShellModel& model, SessionModel& session, InsertModel& inserts, QQmlContext* context,
    std::function<void(uint64_t seq, bool ok, const std::string& message)> unclaimed_set) {
    auto slots = std::make_unique<ToneSlots>();
    slots->picker = std::make_unique<ToneSlotPickerController>([&inserts](uint64_t& insert, std::string& plugin) {
        if (!inserts.panelOpen()) return false;
        const model::Insert* i = inserts.controller().insert_at(inserts.panelTrack(), inserts.panelSlot());
        if (i == nullptr) return false;
        insert = i->id;
        plugin = i->plugin.id;
        return true;
    });
    slots->picker->setLink(file_link(engine, session));
    slots->missing = std::make_unique<MissingModelsController>(MissingModelsController::Source{
        [&session] { return session.engineFolder().toStdString(); },
        [&inserts]() -> const model::Snapshot& { return inserts.controller().snapshot(); }});
    slots->missing->setLink(file_link(engine, session));

    ToneSlotPickerController* picker = slots->picker.get();
    MissingModelsController* missing = slots->missing.get();
    QObject::connect(&inserts, &InsertModel::panelChanged, picker, &ToneSlotPickerController::refresh);
    QObject::connect(&session, &SessionModel::sessionOpened, picker, &ToneSlotPickerController::reset);
    QObject::connect(&session, &SessionModel::sessionOpened, missing, &MissingModelsController::sessionOpened);
    QObject::connect(&inserts, &InsertModel::changed, missing, &MissingModelsController::documentChanged);
    context->setContextProperty(QStringLiteral("toneSlotPicker"), picker);
    context->setContextProperty(QStringLiteral("missingModels"), missing);

    model.setReplyHook(api::kCommandPluginFileGet, [&inserts, picker, missing](const CommandOutcome& r) {
        const bool ok = r.result == DispatchResult::Ok;
        if (inserts.onTrimReply(r.seq, ok, r.message) || picker->onReply(r.seq, ok, r.message)) return;
        missing->onReply(r.seq, ok, r.message);
    });
    model.setReplyHook(api::kCommandPluginFileSet,
                       [&inserts, picker, missing, unclaimed = std::move(unclaimed_set)](const CommandOutcome& r) {
                           const bool ok = r.result == DispatchResult::Ok;
                           if (inserts.onTrimReply(r.seq, ok, r.message) || picker->onReply(r.seq, ok, r.message) ||
                               missing->onReply(r.seq, ok, r.message))
                               return;
                           if (unclaimed) unclaimed(r.seq, ok, r.message);
                       });
    return slots;
}

}  // namespace sonora::ui

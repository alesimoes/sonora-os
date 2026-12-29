// SPDX-License-Identifier: GPL-3.0-or-later
// The tone library picker and the missing-model dialog, wired (tone_slots_hookup.h).
#include "tone_slots_hookup.h"

#include <QQmlContext>

#include <algorithm>
#include <utility>

#include "control_adapter.h"
#include "insert_controller.h"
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

// The insert a panel at (track, slot) shows, through the controller's own
// mapping of strips to the document (a track's inserts, then a bus's).
bool panel_insert(const InsertController& ctl, int track, int slot, uint64_t& insert, std::string& plugin) {
    const model::Snapshot& doc = ctl.snapshot();
    if (!doc.edit) return false;
    const auto is_it = [&](const model::Insert& i) {
        int t = -1, s = -1;
        if (!ctl.locate(i.id, t, s) || t != track || s != slot) return false;
        insert = i.id;
        plugin = i.plugin.id;
        return true;
    };
    for (const auto& t : doc.edit->tracks)
        if (t && std::any_of(t->inserts.begin(), t->inserts.end(), is_it)) return true;
    for (const model::Bus& b : doc.edit->buses)
        if (std::any_of(b.inserts.begin(), b.inserts.end(), is_it)) return true;
    return false;
}

}  // namespace

std::unique_ptr<ToneSlots> wire_tone_slots(
    ControlAdapter& engine, ShellModel& model, SessionModel& session, InsertModel& inserts, QQmlContext* context,
    std::function<void(uint64_t seq, bool ok, const std::string& message)> unclaimed_set) {
    auto wired = std::make_unique<ToneSlots>();
    const ToneSlotPickerController::Panel panel = [&inserts](uint64_t& insert, std::string& plugin) {
        return inserts.panelOpen() &&
               panel_insert(inserts.controller(), inserts.panelTrack(), inserts.panelSlot(), insert, plugin);
    };
    wired->picker = std::make_unique<ToneSlotPickerController>(panel);
    wired->picker->setLink(file_link(engine, session));
    wired->cab_picker = std::make_unique<ToneSlotPickerController>(panel, true);
    wired->cab_picker->setLink(file_link(engine, session));
    wired->missing = std::make_unique<MissingModelsController>(MissingModelsController::Source{
        [&session] { return session.engineFolder().toStdString(); },
        [&inserts]() -> const model::Snapshot& { return inserts.controller().snapshot(); }});
    wired->missing->setLink(file_link(engine, session));

    ToneSlotPickerController* picker = wired->picker.get();
    ToneSlotPickerController* cab = wired->cab_picker.get();
    QObject::connect(&inserts, &InsertModel::panelChanged, cab, &ToneSlotPickerController::refresh);
    QObject::connect(&session, &SessionModel::sessionOpened, cab, &ToneSlotPickerController::reset);
    context->setContextProperty(QStringLiteral("toneCabPicker"), cab);
    MissingModelsController* missing = wired->missing.get();
    QObject::connect(&inserts, &InsertModel::panelChanged, picker, &ToneSlotPickerController::refresh);
    QObject::connect(&session, &SessionModel::sessionOpened, picker, &ToneSlotPickerController::reset);
    QObject::connect(&session, &SessionModel::sessionOpened, missing, &MissingModelsController::sessionOpened);
    QObject::connect(&session, &SessionModel::engineFolderChanged, missing, &MissingModelsController::folderChanged);
    QObject::connect(&inserts, &InsertModel::changed, missing, &MissingModelsController::documentChanged);
    context->setContextProperty(QStringLiteral("toneSlotPicker"), picker);
    context->setContextProperty(QStringLiteral("missingModels"), missing);

    model.setReplyHook(api::kCommandPluginFileGet, [&inserts, picker, cab, missing](const CommandOutcome& r) {
        const bool ok = r.result == DispatchResult::Ok;
        if (inserts.onTrimReply(r.seq, ok, r.message) || picker->onReply(r.seq, ok, r.message) || cab->onReply(r.seq, ok, r.message)) return;
        missing->onReply(r.seq, ok, r.message);
    });
    model.setReplyHook(api::kCommandPluginFileSet,
                       [&inserts, picker, cab, missing, unclaimed = std::move(unclaimed_set)](const CommandOutcome& r) {
                           const bool ok = r.result == DispatchResult::Ok;
                           if (inserts.onTrimReply(r.seq, ok, r.message) || picker->onReply(r.seq, ok, r.message) || cab->onReply(r.seq, ok, r.message) ||
                               missing->onReply(r.seq, ok, r.message))
                               return;
                           if (unclaimed) unclaimed(r.seq, ok, r.message);
                       });
    return wired;
}

}  // namespace sonora::ui

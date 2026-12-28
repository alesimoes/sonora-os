// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_kit_wiring.h"

#include <QLocale>
#include <QQmlContext>
#include <QSettings>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/loop_preview.h"
#include "sonora/api/plugin_files.h"
#include "sonora/platform/file.h"
#include "sonora/ui_drum_kit/kit_process_runner.h"

namespace sonora::ui {

namespace {

constexpr const char* kFolderKey = "drumKits/folder";

QSettings settings() { return QSettings(QStringLiteral("Sonora"), QStringLiteral("sonora-ui")); }

bool insert_at(const InsertController& ctl, int track, int slot, DrumKitController::Target& out) {
    const model::Snapshot& doc = ctl.snapshot();
    if (!doc.edit) return false;
    const auto is_it = [&](const model::Insert& i, const std::string& name) {
        int t = -1, s = -1;
        if (!ctl.locate(i.id, t, s) || t != track || s != slot) return false;
        out = {i.id, i.plugin.id, name};
        return true;
    };
    for (const auto& t : doc.edit->tracks)
        if (t && std::any_of(t->inserts.begin(), t->inserts.end(),
                             [&](const model::Insert& i) { return is_it(i, t->name); }))
            return true;
    for (const model::Bus& b : doc.edit->buses)
        if (std::any_of(b.inserts.begin(), b.inserts.end(),
                        [&](const model::Insert& i) { return is_it(i, b.name); }))
            return true;
    return false;
}

bool has_capability(ControlAdapter& engine, const char* name) {
    const auto& caps = engine.info().capabilities;
    return std::find(caps.begin(), caps.end(), name) != caps.end();
}

std::string work_dir() {
    const std::string cache = platform::user_cache_dir();
    std::error_code ec;
    const std::filesystem::path base =
        cache.empty() ? std::filesystem::temp_directory_path(ec) / "sonora" : std::filesystem::path(cache);
    return (base / "drum-kit-work").string();
}

DrumKitController::Hooks hooks_for(ControlAdapter& engine, ShellModel& model, SessionModel& session,
                                   InsertModel& inserts) {
    DrumKitController::Hooks h;
    h.target = [&inserts](int track, int slot, DrumKitController::Target& out) {
        return insert_at(inserts.controller(), track, slot, out);
    };
    h.send = [&engine](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return engine.send(command, ctx);
    };
    h.preview_available = [&engine] { return has_capability(engine, api::kCapabilityLoopPreview); };
    h.files_available = [&engine] { return has_capability(engine, api::kCapabilityPluginFiles); };
    h.recording = [&model] { return model.recording(); };
    h.set_aligned = [&inserts](std::uint64_t insert, std::string& why) {
        InsertController& ctl = inserts.controller();
        if (!ctl.param_begin(insert, why)) return false;
        const bool set = ctl.param_set(insert, "timing", 1.0f, why);
        std::string end;
        return ctl.param_end(end) && set;
    };
    h.hold = [&session](const std::string& text) { emit session.heldNotice(QString::fromStdString(text)); };
    h.remember_folder = [](const std::string& folder) {
        settings().setValue(QLatin1String(kFolderKey), QString::fromStdString(folder));
    };
    h.folders = drumkit::system_kit_folders();
    h.work_dir = work_dir();
    h.start_folder = settings().value(QLatin1String(kFolderKey)).toString().toStdString();
    h.portuguese = QLocale::system().name().startsWith(QLatin1String("pt"));
    return h;
}

}  // namespace

std::unique_ptr<DrumKitController> wire_drum_kit(QQuickItem* root, QQmlContext* context, ControlAdapter& engine,
                                                 ShellModel& model, SessionModel& session, InsertModel& inserts) {
    DrumKitController::Hooks hooks = hooks_for(engine, model, session, inserts);
    // What a crash left behind: cuts of the user's songs do not stay.
    std::error_code ec;
    std::filesystem::remove_all(hooks.work_dir, ec);
    const std::string dir = hooks.work_dir;
    auto controller = attach_drum_kit(root, std::move(hooks), [dir](std::string& why) {
        return ui_drum_kit::make_kit_process_runner(std::string(), dir, why);
    });
    DrumKitController* c = controller.get();
    context->setContextProperty(QStringLiteral("drumKits"), c);
    const auto chain = [&model](const char* command, auto consume) {
        model.setReplyHook(command, [previous = model.replyHook(command), consume](const CommandOutcome& r) {
            if (!consume(r.seq, r.result == DispatchResult::Ok, r.message) && previous) previous(r);
        });
    };
    chain(api::kCommandPluginFileSet, [c](std::uint64_t seq, bool ok, const std::string& message) {
        return c->onFileReply(seq, ok, message);
    });
    chain(api::kCommandStartLoopPreview, [c](std::uint64_t seq, bool ok, const std::string& message) {
        return c->onPreviewReply(seq, ok, message);
    });
    QObject::connect(&model, &ShellModel::loopPreviewEnded, c,
                     [c](quint32, const QString& path) { c->onPreviewEnded(path.toStdString()); });
    QObject::connect(&session, &SessionModel::sessionOpened, c, &DrumKitController::reset);
    return controller;
}

}  // namespace sonora::ui

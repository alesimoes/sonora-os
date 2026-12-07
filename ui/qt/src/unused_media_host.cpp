// SPDX-License-Identifier: GPL-3.0-or-later
#include "unused_media_host.h"

#include <QQuickItem>
#include <QVariant>
#include <algorithm>

#include "session_model.h"
#include "shell_model.h"

namespace sonora::ui {

namespace {

constexpr const char* kMediaReplies[] = {api::kCommandScanUnusedMedia, api::kCommandUnusedMediaPage,
                                         api::kCommandRemoveUnusedMedia};
constexpr const char* kTrashReplies[] = {api::kCommandListSessionTrash, api::kCommandRestoreTrash,
                                         api::kCommandPurgeTrash};

UnusedMediaLink shell_link(ShellModel& shell) {
    UnusedMediaLink link;
    link.available = [&shell] {
        const auto& caps = shell.engineAdapter().info().capabilities;
        return shell.engineAlive() &&
               std::find(caps.begin(), caps.end(), api::kCapabilityUnusedMedia) != caps.end();
    };
    link.recording = [&shell] { return shell.recording(); };
    link.send = [&shell](const char* command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        return shell.engineAdapter().send(command, ctx);
    };
    link.notice = [&shell](const QString& text) { shell.addNotice(text); };
    return link;
}

}  // namespace

UnusedMediaHost::UnusedMediaHost(QQuickItem* root, ShellModel& shell, SessionModel& session,
                                 CommandRegistry& local)
    : shell_(shell),
      media_(std::make_unique<UnusedMediaModel>(shell_link(shell))),
      trash_(std::make_unique<SessionTrashModel>(shell_link(shell))) {
    UnusedMediaModel* media = media_.get();
    SessionTrashModel* trash = trash_.get();
    for (const char* c : kMediaReplies) {
        shell.setReplyHook(c, [media](const CommandOutcome& r) { media->onReply(r); });
    }
    for (const char* c : kTrashReplies) {
        shell.setReplyHook(c, [trash](const CommandOutcome& r) { trash->onReply(r); });
    }
    // One of the two at a time: each owns the keys while it is up.
    local.install(api::kCommandRemoveUnusedAudio, [media, trash](const CommandContext&) {
        trash->close();
        media->openDialog();
        return true;
    });
    local.install(api::kCommandSessionTrashWindow, [media, trash](const CommandContext&) {
        if (trash->open()) {
            trash->close();
            return true;
        }
        media->close();
        trash->openWindow();
        return true;
    });
    QObject::connect(&session, &SessionModel::sessionOpened, media, &UnusedMediaModel::reset);
    QObject::connect(&session, &SessionModel::sessionOpened, trash, &SessionTrashModel::reset);
    const auto refresh = [media, trash] {
        media->refreshAvailability();
        trash->refreshAvailability();
    };
    // renderChanged is the shell's word that a Hello changed its capabilities.
    QObject::connect(&shell, &ShellModel::renderChanged, media, refresh);
    QObject::connect(&shell, &ShellModel::engineAliveChanged, media, refresh);
    if (root != nullptr) {
        root->setProperty("unusedMedia", QVariant::fromValue(static_cast<QObject*>(media)));
        root->setProperty("sessionTrash", QVariant::fromValue(static_cast<QObject*>(trash)));
    }
}

UnusedMediaHost::~UnusedMediaHost() {
    for (const char* c : kMediaReplies) shell_.clearReplyHook(c);
    for (const char* c : kTrashReplies) shell_.clearReplyHook(c);
}

}  // namespace sonora::ui

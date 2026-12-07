// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_trash_model.h"

#include <QVariantMap>

namespace sonora::ui {

SessionTrashModel::SessionTrashModel(UnusedMediaLink link, QObject* parent)
    : QObject(parent), link_(std::move(link)) {}

QVariantList SessionTrashModel::batches() const {
    QVariantList out;
    for (auto it = list_.batches.rbegin(); it != list_.batches.rend(); ++it) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromStdString(it->name));
        m.insert(QStringLiteral("whenText"), media_date_text(it->created_ms));
        m.insert(QStringLiteral("filesText"), media_files_text(it->files));
        m.insert(QStringLiteral("sizeText"), media_size_text(it->bytes));
        out << m;
    }
    return out;
}

QString SessionTrashModel::totalText() const {
    if (list_.batches.empty()) {
        if (busy()) return QStringLiteral("Reading the trash…");
        // A list that did not arrive is not an empty trash.
        return refusal_.isEmpty() ? QStringLiteral("The session trash is empty.") : QString();
    }
    uint64_t files = 0, bytes = 0;
    for (const api::TrashBatch& b : list_.batches) {
        files += b.files;
        bytes += b.bytes;
    }
    return QStringLiteral("%1 in the trash, %2 still on disk.")
        .arg(media_files_text(files), media_size_text(bytes));
}

void SessionTrashModel::hold(const QString& why, bool also_notice) {
    refusal_ = why;
    if ((also_notice || !open_) && link_.notice) {
        link_.notice(QStringLiteral("Session Trash: ") + why);
    }
}

void SessionTrashModel::send(const char* command, const std::string& argument) {
    command_ = command;
    pending_ = link_.send ? link_.send(command, argument) : 0;
    if (pending_ == 0) hold(QStringLiteral("The engine could not be reached."), false);
}

bool SessionTrashModel::openWindow() {
    if (!available()) {
        if (link_.notice) {
            link_.notice(QStringLiteral("Session Trash: this engine cannot do it."));
        }
        return false;
    }
    open_ = true;
    confirm_text_.clear();
    // A restore or an empty still running answers with the list itself.
    if (pending_ == 0) {
        refusal_.clear();
        list_ = {};
        send(api::kCommandListSessionTrash, {});
    }
    emit changed();
    return true;
}

void SessionTrashModel::close() {
    if (!open_) return;
    open_ = false;
    confirm_text_.clear();
    emit changed();
}

bool SessionTrashModel::refuseWhileRecording() {
    if (!(link_.recording && link_.recording())) return false;
    hold(QStringLiteral("Not while recording: stop first."), false);
    emit changed();
    return true;
}

void SessionTrashModel::restore(const QString& batch) {
    if (busy() || refuseWhileRecording()) return;
    refusal_.clear();
    send(api::kCommandRestoreTrash, batch.toStdString());
    emit changed();
}

void SessionTrashModel::askEmpty() {
    if (busy() || list_.batches.empty() || refuseWhileRecording()) return;
    refusal_.clear();
    asked_.batches.clear();
    uint64_t files = 0, bytes = 0;
    for (const api::TrashBatch& b : list_.batches) {
        asked_.batches.push_back(b.name);
        files += b.files;
        bytes += b.bytes;
    }
    confirm_text_ = QStringLiteral("Delete %1 (%2) permanently? The disk space is freed only by "
                                   "this step, and it cannot be undone: nothing can be restored "
                                   "afterwards.")
                        .arg(media_files_text(files), media_size_text(bytes));
    emit changed();
}

void SessionTrashModel::cancelEmpty() {
    if (confirm_text_.isEmpty()) return;
    confirm_text_.clear();
    emit changed();
}

void SessionTrashModel::confirmEmpty() {
    if (confirm_text_.isEmpty() || busy()) return;
    confirm_text_.clear();
    if (refuseWhileRecording()) return;
    send(api::kCommandPurgeTrash, api::encode_trash_purge(asked_));
    emit changed();
}

void SessionTrashModel::onReply(const CommandOutcome& r) {
    if (pending_ == 0 || r.seq != pending_) return;
    pending_ = 0;
    const bool listing = command_ == api::kCommandListSessionTrash;
    api::TrashList next;
    std::string why;
    if (r.result == DispatchResult::Ok && api::decode_trash_list(r.message, next, why)) {
        list_ = std::move(next);
    } else if (r.result == DispatchResult::Ok) {
        list_ = {};
        hold(QStringLiteral("The engine's list was not understood: ") + QString::fromStdString(why),
             !listing);
    } else {
        uint32_t reason = 0;
        const QString words = media_refusal_text(r, &reason);
        hold(words, reason == static_cast<uint32_t>(api::UnusedMediaRefusal::IoError));
        // Part of it may have been done: show what is there now. A refused
        // list is not asked again, and what was shown before it is dropped.
        if (listing) {
            list_ = {};
        } else {
            send(api::kCommandListSessionTrash, {});
        }
    }
    emit changed();
}

void SessionTrashModel::reset() {
    open_ = false;
    pending_ = 0;
    list_ = {};
    asked_ = {};
    refusal_.clear();
    confirm_text_.clear();
    emit changed();
}

void SessionTrashModel::refreshAvailability() {
    if (!available() && open_) reset();
    emit availabilityChanged();
}

}  // namespace sonora::ui

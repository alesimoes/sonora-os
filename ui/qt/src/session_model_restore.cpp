// SPDX-License-Identifier: GPL-3.0-or-later
//
// Restore from autosave on the session's side (ADR-0303): what the window
// holds while it shows the engine's autosave instead of the saved file, and
// the way back. The engine chooses which bytes open; this only says so.
#include <QDateTime>

#include "session_model.h"
#include "session_model_support.h"

namespace sonora::ui {

QString SessionModel::restoredText() const {
    if (restored_at_ == 0) return {};
    return QStringLiteral("Restored from autosave ") +
           QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(restored_at_))
               .toString(QStringLiteral("HH:mm"));
}

void SessionModel::clearRestored() {
    if (restored_at_ == 0) return;
    restored_at_ = 0;
    emit restoredChanged();
}

void SessionModel::noteRestored(uint64_t at_ms) {
    // What is shown differs from the file, so it reads as modified: Save
    // writes the file, which is what leaves the restored state.
    saved_revision_ = UINT64_MAX;
    seen_dirty_ = false;
    restored_at_ = at_ms;
    emit restoredChanged();
    sync();
    emit sessionChanged();
    // No status-line copy: the strip beside it holds the same words until Save.
}

bool SessionModel::engineIsFresh() const {
    // Each check is a way the engine already holds something: a session of
    // its own folder, edits, a take, or material. Unknown counts as not fresh,
    // so a launch attaches rather than replaces.
    if (!engine_untitled_ || !file_.isEmpty() || overlay_.recording) return false;
    if (doc_.can_undo() || save_waiting_ || save_writing_ || doc_.opening()) return false;
    const model::Snapshot& s = doc_.snapshot();
    if (s.sources && (!s.sources->sources.empty() || !s.sources->midi_sources.empty())) {
        return false;
    }
    for (const auto& track : s.edit->tracks) {
        for (const auto& playlist : track->playlists) {
            if (!playlist->regions.empty()) return false;
        }
        for (const auto& playlist : track->midi_playlists) {
            if (!playlist->regions.empty()) return false;
        }
    }
    return true;
}

void SessionModel::revertToSaved() {
    if (restored_at_ == 0 || file_.isEmpty()) return;
    doc_.discard_autosave([this](bool ok, const std::string& why) {
        if (!ok) {
            // Held: the operator asked for this and must learn it did not happen.
            emit openNotice(QStringLiteral("Not reverted to the saved file: ") + q(why));
            return;
        }
        // The engine's Snapshot holding the saved file is applied by now.
        saved_revision_ = doc_.revision();
        clearRestored();
        seen_dirty_ = false;
        seen_revision_ = UINT64_MAX;
        seen_sel_valid_ = seen_view_valid_ = false;
        updateCounters(true);
        sync();
        emit sessionChanged();
        emit sessionOpened();
        emit notice(QStringLiteral("Reverted to the saved ") + file_);
    });
}

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_model.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "fader_taper.h"
#include "scene_item.h"
#include "edit_clipboard.h"
#include "session_files.h"
#include "session_listing.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/messages.h"
#include "sonora/api/render.h"
#include "sonora/command.h"
#include "sonora/model/render_in_place.h"
#include "sonora/model/session_file.h"
#include "sonora/model/session_template.h"
#include "transport_model.h"
#include "session_model_support.h"

namespace sonora::ui {

using namespace model;

namespace {

// What had to change for `loaded` to open, for the list the window holds.
// O2: a missing sequence file is one too. Its regions opened silent with
// their windows; nothing is dropped, and a save names the file again.
QVariantList repair_rows(const model::Loaded& loaded, const model::SourcePool& pool) {
    QVariantList rows;
    for (const model::Repair& r : loaded.repairs) {
        QVariantMap m;
        m.insert(QStringLiteral("path"), q(r.path));
        m.insert(QStringLiteral("was"), q(r.was));
        m.insert(QStringLiteral("now"), q(r.now));
        m.insert(QStringLiteral("why"), q(r.why));
        rows << m;
    }
    for (const model::MissingSequence& ms : loaded.missing_sequences) {
        std::string where = ms.regions.front();
        if (ms.regions.size() > 1) where += " and " + std::to_string(ms.regions.size() - 1) + " more";
        std::string why_missing = ms.why;
        const model::MidiSource* take =
            ms.sources.empty() ? nullptr : pool.find_midi(ms.sources.front());
        if (take != nullptr) why_missing += "; its take " + take->path + " is kept";
        QVariantMap m;
        m.insert(QStringLiteral("path"), q(where));
        m.insert(QStringLiteral("was"), q(ms.ref.file));
        m.insert(QStringLiteral("now"), QStringLiteral("MIDI data missing: silent, not editable"));
        m.insert(QStringLiteral("why"), q(why_missing));
        rows << m;
    }
    return rows;
}

}  // namespace

bool SessionModel::openSessionFile(const QString& file, bool discard, std::string& why,
                                   bool restore) {
    if (overlay_.recording) {
        why = "a take is open; stop recording before opening another session";
        return false;
    }
    if (save_waiting_) {
        why = "a save is waiting for the plugins' state; open the session once it is saved";
        return false;
    }
    if (save_writing_) {
        why = "the engine is still writing a save; open the session once it is saved";
        return false;
    }
    if (dirty() && !discard) {
        why = "this session has unsaved edits; save it first, or open with \"Discard edits\"";
        return false;
    }
    std::string bytes;
    model::Loaded loaded;
    if (!read_session_file(file, bytes, loaded, why)) {
        // Held: the reason names a place in the file, more than the status
        // line's moment lets anyone read.
        emit openNotice(file + QStringLiteral(" was not opened: ") + q(why));
        return false;
    }
    const uint32_t rate = ctl_.snapshot().settings.sample_rate;
    if (loaded.snapshot.settings.sample_rate != rate) {
        // The operator's discard is given: the engine's restart drops what
        // the old session held, and the retry must not ask again.
        return switchRateThen(
            loaded.snapshot.settings.sample_rate, QFileInfo(file).fileName(),
            [this, file, restore](std::string& w) { return openSessionFile(file, true, w, restore); },
            "the session is at " + std::to_string(loaded.snapshot.settings.sample_rate) +
                " Hz and this system runs at " + std::to_string(rate) + " Hz",
            why);
    }
    const std::shared_ptr<const model::SourcePool> pool = loaded.snapshot.sources;
    const std::string path = QFileInfo(file).absoluteFilePath().toStdString();
    const bool sent = restore ? doc_.reset_restoring(std::move(loaded.snapshot), path, why)
                              : doc_.reset(std::move(loaded.snapshot), path, why);
    if (!sent) {
        emit openNotice(file + QStringLiteral(" was not opened: ") + q(why));
        return false;
    }
    ctl_.document_replaced();
    live_.clear();
    // Another session now: a New from Template's Save As still waiting is not its.
    after_open_.reset();
    making_from_template_ = false;
    before_open_.valid = true;
    before_open_.opened = file;
    before_open_.file = file_;
    before_open_.saved_revision = saved_revision_;
    before_open_.save_generation = save_generation_;
    before_open_.saved_bytes = saved_bytes_;
    before_open_.repairs = repairs_;
    before_open_.restored_at = restored_at_;
    emit openNotice(QString());
    clearRestored();
    file_ = file;
    // A repaired session is not the file on disk: it reads as modified, so
    // Save writes it and another Open asks first.
    saved_revision_ = loaded.repairs.empty() ? doc_.revision() : UINT64_MAX;
    save_generation_ = loaded.save_generation;
    saved_bytes_ = std::move(bytes);
    seen_dirty_ = false;
    // Everything the windows show came from the old session.
    seen_revision_ = UINT64_MAX;
    seen_sel_valid_ = seen_view_valid_ = false;
    updateCounters(true);
    sync();
    emit sessionChanged();
    emit sessionOpened();
    rememberSession();
    setRepairs(repair_rows(loaded, *pool));
    QString said = QStringLiteral("Opened ") + file_;
    if (!loaded.repairs.empty()) {
        said += QStringLiteral(", with %1 value%2 repaired to open (listed below); save to keep them")
                    .arg(loaded.repairs.size())
                    .arg(loaded.repairs.size() == 1 ? QString() : QStringLiteral("s"));
    }
    if (!loaded.missing_sequences.empty()) {
        said += QStringLiteral(", with %1 MIDI sequence file%2 missing (listed below)")
                    .arg(loaded.missing_sequences.size())
                    .arg(loaded.missing_sequences.size() == 1 ? QString() : QStringLiteral("s"));
    }
    emit notice(said);
    return true;
}

void SessionModel::setRepairs(QVariantList r) {
    if (r.isEmpty() && repairs_.isEmpty()) return;
    repairs_ = std::move(r);
    emit repairsChanged();
}

void SessionModel::dismissRepair(int index) {
    if (index < 0 || index >= repairs_.size()) return;
    repairs_.removeAt(index);
    emit repairsChanged();
}

void SessionModel::openWasRefused(const QString& why, bool later_load) {
    // A New from Template's Save As is for the session the engine refused,
    // unless a later Load, which may be the template's, is still out.
    if (!later_load) {
        after_open_.reset();
        making_from_template_ = false;
    }
    if (later_load) {
        // What is shown is the later Open's session, and the window names
        // it. What that Open remembered is the refused session, so its own
        // refusal must clear rather than give this one back.
        before_open_ = BeforeOpen{};
        emit openNotice(QStringLiteral("A session was not opened: ") + why);
        return;
    }
    if (!before_open_.valid) {
        const QString refused = file_;
        openWasLost();
        emit openNotice((refused.isEmpty() ? QStringLiteral("A session") : refused) +
                        QStringLiteral(" was not opened: ") + why);
        return;
    }
    BeforeOpen b = std::move(before_open_);
    before_open_ = BeforeOpen{};
    ctl_.document_replaced();
    live_.clear();
    file_ = b.file;
    saved_revision_ = b.saved_revision;
    save_generation_ = b.save_generation;
    saved_bytes_ = std::move(b.saved_bytes);
    restored_at_ = b.restored_at;
    emit restoredChanged();
    seen_dirty_ = false;
    seen_revision_ = UINT64_MAX;
    seen_sel_valid_ = seen_view_valid_ = false;
    updateCounters(true);
    setRepairs(std::move(b.repairs));
    sync();
    emit sessionChanged();
    emit openNotice(b.opened + QStringLiteral(" was not opened: ") + why + QStringLiteral("; ") +
                    (file_.isEmpty() ? QStringLiteral("the session before it")
                                     : file_) +
                    QStringLiteral(" is shown"));
}

void SessionModel::openWasLost() {
    after_open_.reset();
    making_from_template_ = false;
    before_open_ = BeforeOpen{};
    const QString lost = file_;
    file_.clear();
    saved_bytes_.clear();
    save_generation_ = 0;
    // Nothing on disk holds what is shown, so it reads as unsaved.
    saved_revision_ = UINT64_MAX;
    // What is shown is the engine's document, not the repaired file.
    setRepairs({});
    seen_revision_ = UINT64_MAX;
    sync();
    emit sessionChanged();
    if (!lost.isEmpty()) {
        emit openNotice(lost + QStringLiteral(" was not opened: the engine was unreachable. "
                                              "Open it again."));
    }
}

bool SessionModel::openRecordingFolder(const QString& folder, bool discard, std::string& why) {
    if (overlay_.recording) {
        why = "a take is open; stop recording before opening another session";
        return false;
    }
    if (save_waiting_ || save_writing_) {
        why = "a save is still being written; open the recording once it is saved";
        return false;
    }
    if (dirty() && !discard) {
        why = "this session has unsaved edits; save it first, or open with \"Discard edits\"";
        return false;
    }
    const Snapshot& now = ctl_.snapshot();
    // The engine's autosave of it, when there is one: its tracks, edits and
    // mix as they were less than a minute before it stopped.
    model::Loaded loaded;
    std::string bytes, unreadable;
    const QString autosave =
        autosave_file_of(QDir(folder).filePath(QFileInfo(folder).fileName() + QStringLiteral(".sonora")));
    const bool autosaved = QFileInfo(autosave).isFile() && read_session_file(autosave, bytes, loaded, unreadable);
    if (autosaved && loaded.snapshot.settings.sample_rate != now.settings.sample_rate) {
        const uint32_t rate = loaded.snapshot.settings.sample_rate;
        return switchRateThen(
            rate, QFileInfo(folder).fileName(),
            [this, folder](std::string& w) { return openRecordingFolder(folder, true, w); },
            "the session is at " + std::to_string(rate) + " Hz and this system runs at " +
                std::to_string(now.settings.sample_rate) + " Hz",
            why);
    }
    // Without one, an empty session. The engine records into this session's
    // tracks, so it has as many; its takes are offered for placing once it is
    // open.
    Snapshot empty = make_empty_session(static_cast<uint32_t>(now.edit->tracks.size()),
                                        now.settings.sample_rate);
    const QString name = QFileInfo(folder).fileName();
    empty.settings.name = name.toStdString();
    empty.settings.session_id = model::new_session_id();
    const std::shared_ptr<const model::SourcePool> pool = loaded.snapshot.sources;
    if (autosaved && loaded.snapshot.settings.session_id.empty()) {
        loaded.snapshot.settings.session_id = empty.settings.session_id;
    }
    const std::string path = QFileInfo(folder).absoluteFilePath().toStdString();
    if (!doc_.reset(std::move(autosaved ? loaded.snapshot : empty), path, why)) {
        emit openNotice(folder + QStringLiteral(" was not opened: ") + q(why));
        return false;
    }
    ctl_.document_replaced();
    live_.clear();
    // Another session now: a New from Template's Save As still waiting is not its.
    after_open_.reset();
    making_from_template_ = false;
    before_open_.valid = true;
    before_open_.opened = folder;
    before_open_.file = file_;
    before_open_.saved_revision = saved_revision_;
    before_open_.save_generation = save_generation_;
    before_open_.saved_bytes = saved_bytes_;
    before_open_.repairs = repairs_;
    before_open_.restored_at = restored_at_;
    emit openNotice(QString());
    clearRestored();
    file_.clear();
    saved_bytes_.clear();
    save_generation_ = 0;
    // No session file holds what the autosave brought back.
    saved_revision_ = autosaved ? UINT64_MAX : doc_.revision();
    seen_dirty_ = false;
    seen_revision_ = UINT64_MAX;
    seen_sel_valid_ = seen_view_valid_ = false;
    setRepairs(autosaved && pool ? repair_rows(loaded, *pool) : QVariantList());
    updateCounters(true);
    sync();
    emit sessionChanged();
    // The recording is another session: the windows' views of the old one
    // go back to their defaults, as they do for a session file.
    emit sessionOpened();
    if (!unreadable.empty()) {
        emit openNotice(QStringLiteral("The autosave of ") + name + QStringLiteral(" cannot be read, so only its takes "
                                                                                 "are offered: ") +
                        q(unreadable));
    }
    emit notice(autosaved ? QStringLiteral("Recovered ") + name + QStringLiteral(" from its autosave; save to keep it")
                          : QStringLiteral("Opened the unsaved recording ") + name +
                                QStringLiteral("; place its takes, then save to name it"));
    return true;
}

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
// The missing-model dialog's QObject (missing_models_controller.h).
#include "missing_models_controller.h"

#include <QUrl>
#include <QVariantMap>

#include <utility>

namespace sonora::ui {

namespace {

namespace tm = ui_tone_match;

QString q(const std::string& s) { return QString::fromStdString(s); }

std::vector<tm::PickerSlot> slots_of(const api::InsertInfo* info) {
    std::vector<tm::PickerSlot> out;
    if (info == nullptr) return out;
    for (const api::PluginFileSlotInfo& s : info->files) out.push_back({s.id, s.name, s.extensions, s.path});
    return out;
}

}  // namespace

MissingModelsController::MissingModelsController(Source source, QObject* parent)
    : QObject(parent), source_(std::move(source)) {}

void MissingModelsController::setLink(TrimFiles::Link link) {
    // A refused set is this dialog's own line, beside the item, and held too.
    files_ = std::make_unique<TrimFiles>(std::move(link));
}

void MissingModelsController::setRoot(const std::string& root) { shelf_ = tm::SharedShelf(root); }

void MissingModelsController::check() {
    notes_.clear();
    waiting_.clear();
    if (files_) files_->reset();
    const std::string folder = source_.folder ? source_.folder() : std::string();
    missing_ = folder.empty() || !source_.snapshot ? std::vector<tm::MissingModel>()
                                                   : tm::find_missing_models(folder, source_.snapshot(), shelf_);
    open_ = !missing_.empty();
    // The slots are needed to send a repair: asked now, answered before the
    // operator has read the list.
    if (files_)
        for (const tm::MissingModel& m : missing_) files_->request(m.insert);
    rebuild();
}

void MissingModelsController::sessionOpened() {
    armed_ = true;
    documentChanged();
}

void MissingModelsController::documentChanged() {
    if (!armed_) return;
    check();
    const std::string folder = source_.folder ? source_.folder() : std::string();
    if (!folder.empty() && source_.snapshot && !source_.snapshot().mix.inserts.empty()) armed_ = false;
}

void MissingModelsController::folderChanged() {
    // Only a list already raised: a later Save As must not raise a new one.
    if (armed_ || !missing_.empty()) check();
}

void MissingModelsController::rebuild() {
    QVariantList items;
    int index = 0;
    for (const tm::MissingModel& m : missing_) {
        QVariantMap row;
        row["index"] = index++;
        row["track"] = q(m.track);
        row["plugin"] = q(m.plugin);
        row["file"] = q(m.file);
        row["kind"] = q(m.kind);
        row["problem"] = q(m.problem);
        row["inLibrary"] = m.in_library;
        row["libraryName"] = q(m.library_name);
        const auto note = notes_.find(m.path);
        row["note"] = note == notes_.end() ? QString() : q(note->second);
        row["busy"] = waiting_.count(m.path) != 0 || (files_ && files_->busy(m.insert));
        items.push_back(row);
    }
    items_ = items;
    emit changed();
}

void MissingModelsController::send(int index, const tm::RelinkAnswer& answer) {
    const tm::MissingModel& m = missing_[static_cast<std::size_t>(index)];
    notes_[m.path] = answer.text;
    if (answer.ok) {
        waiting_[m.path] = answer.path;
        flush();
    }
    rebuild();
}

// Sends what waits for an insert whose slots the engine has answered.
void MissingModelsController::flush() {
    if (!files_) return;
    for (const tm::MissingModel& m : missing_) {
        const auto w = waiting_.find(m.path);
        if (w == waiting_.end()) continue;
        const api::InsertInfo* info = files_->info(m.insert);
        if (info == nullptr) {
            files_->request(m.insert);
            continue;
        }
        const std::string slot = tm::slot_for(m, slots_of(info));
        if (slot.empty())
            notes_[m.path] = "This plug-in has no slot for the file on this engine. Open the insert and choose it there.";
        else if (!files_->choose(m.insert, slot, w->second))
            notes_[m.path] = "The file could not be sent to the plug-in. Open the insert and choose it there.";
        waiting_.erase(w);
    }
}

void MissingModelsController::useLibrary(int index) {
    if (index < 0 || index >= count()) return;
    send(index, tm::relink_from_library(missing_[static_cast<std::size_t>(index)], shelf_));
}

void MissingModelsController::locate(int index, const QString& url, bool import) {
    if (index < 0 || index >= count()) return;
    const QUrl u(url);
    const std::string path = (u.isLocalFile() ? u.toLocalFile() : url).toStdString();
    send(index, tm::relink_from_file(missing_[static_cast<std::size_t>(index)], path, shelf_, import));
}

bool MissingModelsController::onReply(uint64_t seq, bool ok, const std::string& message) {
    if (!files_) return false;
    std::vector<bool> was_busy;
    for (const tm::MissingModel& m : missing_) was_busy.push_back(files_->busy(m.insert));
    if (!files_->on_reply(seq, ok, message)) return false;
    files_->take_changed();
    // The answer to a set this dialog sent: the file was checked against the
    // missing one's sha256 before it went, so an accepted set repairs the
    // item; a refused one keeps it, with the engine's words beside it.
    std::vector<tm::MissingModel> left;
    for (std::size_t i = 0; i < missing_.size(); ++i) {
        const bool answered = was_busy[i] && !files_->busy(missing_[i].insert);
        if (answered && ok) continue;
        if (answered) notes_[missing_[i].path] = message.empty() ? std::string("The engine refused the file.") : message;
        left.push_back(std::move(missing_[i]));
    }
    missing_ = std::move(left);
    flush();
    rebuild();
    return true;
}

void MissingModelsController::dismiss() {
    if (!open_) return;
    open_ = false;
    emit changed();
}

void MissingModelsController::reopen() {
    if (open_ || missing_.empty()) return;
    open_ = true;
    emit changed();
}

}  // namespace sonora::ui

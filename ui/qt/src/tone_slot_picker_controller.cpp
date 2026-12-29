// SPDX-License-Identifier: GPL-3.0-or-later
// The tone library in an amp or cabinet panel (tone_slot_picker_controller.h).
#include "tone_slot_picker_controller.h"

#include <QVariantList>

#include <utility>
#include <vector>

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

ToneSlotPickerController::ToneSlotPickerController(Panel panel, bool response, QObject* parent)
    : QObject(parent), panel_(std::move(panel)), response_(response) {
    view_["visible"] = false;
}

void ToneSlotPickerController::setLink(TrimFiles::Link link) {
    hold_ = link.hold;
    files_ = std::make_unique<TrimFiles>(std::move(link));
}

void ToneSlotPickerController::setRoot(const std::string& root) {
    shelf_ = tm::SharedShelf(root);
    refresh();
}

void ToneSlotPickerController::hold(const std::string& text) const {
    if (hold_) hold_(text);
}

void ToneSlotPickerController::setQuery(const QString& query) {
    if (query == query_) return;
    query_ = query;
    refresh();
}

void ToneSlotPickerController::reset() {
    if (files_) files_->reset();
    refresh();
}

void ToneSlotPickerController::refresh() {
    QVariantMap view;
    view["visible"] = false;
    uint64_t insert = 0;
    std::string plugin;
    ampcab::LibraryKind kind = ampcab::LibraryKind::Nam;
    std::string slot_id;
    if (files_ && panel_ && panel_(insert, plugin) && tm::picker_target(plugin, kind, slot_id, response_)) {
        files_->request(insert);
        const tm::PickerView v =
            tm::build_picker(shelf_, plugin, slots_of(files_->info(insert)), query_.trimmed().toStdString(), response_);
        view["visible"] = v.visible;
        view["slotId"] = q(v.slot_id);
        view["title"] = q(v.title);
        view["current"] = q(v.current);
        view["currentInLibrary"] = v.current_in_library;
        view["emptyText"] = q(v.empty_text);
        view["busy"] = files_->busy(insert);
        QVariantList rows;
        for (const tm::PickerRow& r : v.rows) {
            QVariantMap m;
            m["sha256"] = q(r.sha256);
            m["name"] = q(r.name);
            m["detail"] = q(r.detail);
            m["licence"] = q(r.licence);
            m["present"] = r.present;
            m["current"] = r.current;
            rows.push_back(m);
        }
        view["rows"] = rows;
    }
    if (view == view_) return;
    view_ = view;
    emit changed();
}

void ToneSlotPickerController::choose(const QString& sha256) {
    uint64_t insert = 0;
    std::string plugin, path, name, why, slot_id;
    ampcab::LibraryKind kind = ampcab::LibraryKind::Nam;
    if (!files_ || !panel_ || !panel_(insert, plugin) || !tm::picker_target(plugin, kind, slot_id, response_)) return;
    if (!shelf_.file_of(sha256.toStdString(), path, name, why)) {
        hold("Not loaded: " + why);
        return;
    }
    files_->choose(insert, slot_id, path);
    refresh();
}

void ToneSlotPickerController::clear() {
    uint64_t insert = 0;
    std::string plugin, slot_id;
    ampcab::LibraryKind kind = ampcab::LibraryKind::Nam;
    if (!files_ || !panel_ || !panel_(insert, plugin) || !tm::picker_target(plugin, kind, slot_id, response_)) return;
    files_->choose(insert, slot_id, std::string());
    refresh();
}

bool ToneSlotPickerController::onReply(uint64_t seq, bool ok, const std::string& message) {
    if (!files_ || !files_->on_reply(seq, ok, message)) return false;
    files_->take_changed();
    refresh();
    return true;
}

}  // namespace sonora::ui

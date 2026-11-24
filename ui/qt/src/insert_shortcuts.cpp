// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_shortcuts.h"

#include "insert_chain_move.h"

namespace sonora::ui {

namespace {
constexpr int kSlots = static_cast<int>(model::kInsertSlots);
}

InsertShortcuts::InsertShortcuts(InsertModel& inserts, SessionModel& session, QObject* parent)
    : QObject(parent), inserts_(inserts), session_(session) {
    // A cursor from another session would aim at a strip that may not exist.
    connect(&session_, &SessionModel::sessionOpened, this, &InsertShortcuts::reset);
}

void InsertShortcuts::reset() {
    track_ = -1;
    slot_ = 0;
    emit cursorChanged();
}

bool InsertShortcuts::refuse(const std::string& why) {
    session_.reportRouting(false, why);
    return false;
}

bool InsertShortcuts::aim(int strip) {
    if (strip < 0 || strip >= inserts_.controller().strip_count()) {
        return refuse("no strip is selected; select a track to work on its inserts");
    }
    if (strip != track_) {
        track_ = strip;
        emit cursorChanged();
    }
    return true;
}

bool InsertShortcuts::aim_at_insert(int strip) {
    if (!aim(strip)) return false;
    if (!inserts_.controller().slot(track_, slot_).present) {
        return refuse("slot " + slot_letter(slot_) + " of " +
                      inserts_.controller().strip_name(track_) +
                      " is empty; choose a slot that holds a plug-in");
    }
    return true;
}

bool InsertShortcuts::step(int strip, int delta) {
    if (!aim(strip)) return false;
    slot_ = (slot_ + delta + kSlots) % kSlots;
    emit cursorChanged();
    session_.reportRouting(true, std::string());
    return true;
}

bool InsertShortcuts::browse(int strip) {
    if (!aim(strip)) return false;
    inserts_.openBrowser(track_, slot_);
    return true;
}

bool InsertShortcuts::bypass(int strip) {
    if (!aim_at_insert(strip)) return false;
    inserts_.toggleBypass(track_, slot_);
    return true;
}

bool InsertShortcuts::remove(int strip) {
    if (!aim_at_insert(strip)) return false;
    inserts_.remove(track_, slot_);
    return true;
}

bool InsertShortcuts::editor(int strip) {
    if (!aim_at_insert(strip)) return false;
    inserts_.openPanel(track_, slot_);
    inserts_.toggleEditor();
    return true;
}

bool InsertShortcuts::compare(int strip) {
    if (!aim_at_insert(strip)) return false;
    inserts_.openPanel(track_, slot_);
    inserts_.toggleCompare();
    return true;
}

bool InsertShortcuts::move(int strip, int delta) {
    if (!aim(strip)) return false;
    int landed = slot_;
    std::string why;
    const bool ok = move_in_chain(inserts_.controller(), track_, slot_, delta, landed, why);
    if (!ok) return refuse(why);
    slot_ = landed;
    emit cursorChanged();
    // Also re-publishes the document, which the strips redraw from.
    session_.reportRouting(true, std::string());
    return true;
}

void InsertShortcuts::installCommands(CommandRegistry& local) {
    const auto install = [&](const char* id, bool (InsertShortcuts::*act)(int)) {
        local.install(id, [this, act](const CommandContext& ctx) { return (this->*act)(ctx.target); });
    };
    install("slot.browse", &InsertShortcuts::browse);
    install("slot.bypass", &InsertShortcuts::bypass);
    install("slot.remove", &InsertShortcuts::remove);
    install("slot.editor", &InsertShortcuts::editor);
    install("slot.compare", &InsertShortcuts::compare);
    local.install("slot.next", [this](const CommandContext& c) { return step(c.target, 1); });
    local.install("slot.previous", [this](const CommandContext& c) { return step(c.target, -1); });
    local.install("slot.move_up", [this](const CommandContext& c) { return move(c.target, -1); });
    local.install("slot.move_down", [this](const CommandContext& c) { return move(c.target, 1); });
}

}  // namespace sonora::ui

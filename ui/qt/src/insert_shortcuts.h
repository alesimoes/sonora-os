// SPDX-License-Identifier: GPL-3.0-or-later
//
// The keyboard way into an insert slot: the slot.* commands. Slots A to J
// of a strip have a cursor (which slot the next key acts on), and keys
// browse, bypass, remove, open the editor of, reorder and A/B-compare the
// insert under it. Every action is the mouse's own, called through
// InsertModel, so a key and a click can never disagree about an outcome;
// only what the mouse cannot say (an empty slot, no strip selected, a full
// chain) is refused here, and held in the window as the routing notice, not
// left to the 2.5 s status line.
#pragma once

#include <QObject>
#include <string>

#include "insert_model.h"
#include "session_model.h"
#include "sonora/command.h"

namespace sonora::ui {

class InsertShortcuts : public QObject {
    Q_OBJECT
    // Where the cursor is, for a slot to draw it: -1 until a slot.* key
    // has been pressed in this session.
    Q_PROPERTY(int cursorTrack READ cursorTrack NOTIFY cursorChanged)
    Q_PROPERTY(int cursorSlot READ cursorSlot NOTIFY cursorChanged)

public:
    InsertShortcuts(InsertModel& inserts, SessionModel& session, QObject* parent = nullptr);

    // Installs slot.* in the interface's registry, before KeyRouter::prepare().
    void installCommands(CommandRegistry& local);

    int cursorTrack() const { return track_; }
    int cursorSlot() const { return track_ < 0 ? -1 : slot_; }

    // One per command; `strip` is the command's target (the selected track
    // when the key names none). Each returns false after holding its reason.
    bool step(int strip, int delta);
    bool browse(int strip);
    bool bypass(int strip);
    bool remove(int strip);
    bool editor(int strip);
    bool compare(int strip);
    bool move(int strip, int delta);

signals:
    void cursorChanged();

private:
    // Puts the cursor on `strip`; its slot carries over from one strip to
    // the next. False, held, when there is no such strip.
    bool aim(int strip);
    // aim(), and the slot must hold an insert.
    bool aim_at_insert(int strip);
    bool refuse(const std::string& why);
    void reset();

    InsertModel& inserts_;
    SessionModel& session_;
    int track_ = -1;
    int slot_ = 0;
};

}  // namespace sonora::ui

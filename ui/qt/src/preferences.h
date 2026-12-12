// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Preferences: what the operator chooses once per machine and finds
// as it was left. Kept in a small JSON file apart from every session
// (a session carries what the session is, not how this operator works).
// Only choices the interface can honour are here. The engine's own settings
// (autosave, backups, AutoMatch, device, buffer, record folder) are the
// engine's to keep: EngineSettingsControls below shows its Report and asks
// it to change them.
#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <string>

#include "edit_controller.h"
#include "folder_picker.h"
#include "nudge_value.h"
#include "time_format.h"
#include "sonora/api/engine_settings.h"

namespace sonora::ui {

struct Preferences {
    TimeFormat counter = TimeFormat::BarsBeats;
    GridValue grid = GridValue::Beat;
    EditMode mode = EditMode::Slip;
    // Version 3: how far Nudge moves by default (ADR-0149).
    NudgeValue nudge = NudgeValue::FollowGrid;
    // Version 2. Toggles on the wire, so they are applied by comparing with
    // the state block (transport_prefs.h), never by blind toggling.
    bool click_at_start = false;
    bool count_off_at_start = false;
    // Version 4: the operator's loop folder, read by the loop browser beside
    // the session's own "loops" folder and ~/Loops. Empty: none named.
    std::string loop_folder;
    // Version 5 (ADR-0303): at launch, go back to the last session, and open
    // it as of a newer autosave. Interface preferences, not engine settings.
    bool reopen_last = true;
    bool restore_autosave = true;
    // Version 6 (ADR-0374): which pixel Zoom In/Out hold still.
    ZoomAnchor zoom_anchor = ZoomAnchor::Centre;
    // Version 7 (ADR-0376): the Trim and Grabber sub-modes, kept as they were
    // left. A file without them (versions 1 to 6) opens on Standard and Time.
    TrimMode trim_mode = TrimMode::Standard;
    GrabMode grab_mode = GrabMode::Time;
};

// $SONORA_PREFERENCES_FILE, else $XDG_CONFIG_HOME/sonora/preferences.json.
QString default_preferences_file();

// A missing file is the defaults. A file that cannot be read, is not what
// this version writes, or names a value it does not know is refused with the
// reason in `why` and `out` left as it was: a preference that silently reads
// as something else is worse than one that says it was not read.
bool load_preferences(const QString& file, Preferences& out, std::string& why);
bool save_preferences(const QString& file, const Preferences& prefs, std::string& why);

// The engine's settings (protocol 71, ADR-0204; the record folder from 76)
// as its last Report holds them, for the Preferences window (context
// property `engineSettings`). A value is sent whole; the shown values change
// only when a Report answers, so a refused value shows the engine's reason
// and keeps the old one. Nothing is sent before the first Report: the
// values not being changed would otherwise go out as this build's defaults
// and overwrite what the engine holds. The record folder's chooser,
// `recordFolderPicker`, only browses; the folder it gives is sent here.
class EngineSettingsControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool reported READ reported NOTIFY changed)
    Q_PROPERTY(QString autosave READ autosave NOTIFY changed)
    Q_PROPERTY(QString backups READ backups NOTIFY changed)
    Q_PROPERTY(QString autosaveKeep READ autosaveKeep NOTIFY changed)
    Q_PROPERTY(QString automatch READ automatch NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)
    Q_PROPERTY(QString buffer READ buffer NOTIFY changed)
    Q_PROPERTY(QString recordFolder READ recordFolder NOTIFY changed)
    Q_PROPERTY(bool recordFolderInUse READ recordFolderInUse NOTIFY changed)
    Q_PROPERTY(QObject* recordFolderPicker READ recordFolderPickerObject CONSTANT)
    Q_PROPERTY(QString pendingText READ pendingText NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)

public:
    // The request's seq, or 0 when the engine has no settings path.
    using Send = std::function<uint64_t(const api::EngineSettingsSet&)>;
    explicit EngineSettingsControls(QObject* parent = nullptr) : QObject(parent), picker_(this) {}
    void set_sender(Send send) { send_ = std::move(send); }
    // `what`: autosave, autosavekeep, backups, automatch, device, buffer or recordfolder
    // ("sessions folder" or empty: the engine's sessions folder). False when
    // nothing was sent; refusal() says why.
    Q_INVOKABLE bool set(const QString& what, const QString& value);
    void on_report(const api::EngineSettingsReport& report);
    // Opens the chooser at the folder held, or home when it is the sessions
    // folder.
    Q_INVOKABLE void browseRecordFolder() {
        picker_.show(QString::fromStdString(eng_.record_folder));
    }

    const api::EngineSettings& settings() const { return eng_; }
    bool reported() const { return reported_; }
    QString autosave() const;
    QString backups() const;
    QString autosaveKeep() const;
    QString automatch() const;
    QString device() const;
    QString buffer() const;
    QString recordFolder() const;
    // False while the engine holds a folder new sessions do not go to
    // (kSettingsPendingRecordFolder): the row must not claim they do.
    bool recordFolderInUse() const { return (pending_ & api::kSettingsPendingRecordFolder) == 0; }
    FolderPicker* recordFolderPicker() { return &picker_; }
    QObject* recordFolderPickerObject() { return &picker_; }
    QString pendingText() const;
    const QString& refusal() const { return refusal_; }
    bool pending() const { return pending_ != 0; }

signals:
    void changed();

private:
    void refuse(QString why);

    api::EngineSettings eng_;
    bool reported_ = false;
    QString refusal_;
    uint32_t pending_ = 0;
    Send send_;
    FolderPicker picker_;
};

}  // namespace sonora::ui

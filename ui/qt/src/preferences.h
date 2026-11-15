// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Preferences: what the operator chooses once per machine and finds
// as it was left. Kept in a small JSON file apart from every session
// (a session carries what the session is, not how this operator works).
// Only choices the interface can honour are here. The audio device, the
// buffer and the engine's folders belong to the engine and are shown, not
// offered, until the protocol can change them.
#pragma once

#include <QString>
#include <functional>
#include <string>

#include "edit_controller.h"
#include "time_format.h"
#include "sonora/api/engine_settings.h"

namespace sonora::ui {

struct Preferences {
    TimeFormat counter = TimeFormat::BarsBeats;
    GridValue grid = GridValue::Beat;
    EditMode mode = EditMode::Slip;
    // Version 2. Toggles on the wire, so they are applied by comparing with
    // the state block (transport_prefs.h), never by blind toggling.
    bool click_at_start = false;
    bool count_off_at_start = false;
};

// $SONORA_PREFERENCES_FILE, else $XDG_CONFIG_HOME/sonora/preferences.json.
QString default_preferences_file();

// A missing file is the defaults. A file that cannot be read, is not what
// this version writes, or names a value it does not know is refused with the
// reason in `why` and `out` left as it was: a preference that silently reads
// as something else is worse than one that says it was not read.
bool load_preferences(const QString& file, Preferences& out, std::string& why);
bool save_preferences(const QString& file, const Preferences& prefs, std::string& why);

// The engine's five settings (protocol 71) as its last Report holds them.
// A value is sent whole; the shown values change only when a Report answers,
// so a refused value shows the engine's reason and keeps the old one.
class EngineSettingsControls {
public:
    using Send = std::function<void(const api::EngineSettingsSet&)>;
    void set_sender(Send send) { send_ = std::move(send); }
    bool set(const QString& what, const QString& value);
    void on_report(const api::EngineSettingsReport& report);
    const api::EngineSettings& settings() const { return eng_; }
    const QString& refusal() const { return refusal_; }
    bool pending() const { return pending_ != 0; }

private:
    api::EngineSettings eng_;
    QString refusal_;
    uint32_t pending_ = 0;
    Send send_;
};

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The assistant's settings in QSettings (assistant/enabled, assistant/model),
// the same organisation and application as the rest of the interface. A value
// that is missing or is not a bool reads as off.
#pragma once

#include <QSettings>

#include "assistant_prefs.h"

namespace sonora::ui {

class QSettingsAssistantPrefs final : public AssistantPrefsStore {
public:
    bool enabled() const override;
    void set_enabled(bool on) override;
    std::string model() const override;
    void set_model(const std::string& name) override;

private:
    mutable QSettings store_{QStringLiteral("Sonora"), QStringLiteral("sonora-ui")};
};

// $SONORA_ASSISTANT_KEY_FILE, else $XDG_CONFIG_HOME/sonora/assistant.key.
QString default_assistant_key_file();

}  // namespace sonora::ui

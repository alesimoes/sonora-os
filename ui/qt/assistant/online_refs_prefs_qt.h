// SPDX-License-Identifier: GPL-3.0-or-later
//
// Online-reference preferences in QSettings (online_references/*), beside
// assistant/*. A value that is missing or of the wrong type reads as its
// default: off, no acknowledgement, audio not kept.
#pragma once

#include <QSettings>

#include "online_refs_prefs.h"

namespace sonora::ui {

class QSettingsOnlineRefsPrefs final : public OnlineRefsPrefsStore {
public:
    bool enabled() const override;
    void set_enabled(bool on) override;
    int ack_version() const override;
    std::string ack_date() const override;
    void set_ack(int version, const std::string& date) override;
    bool keep_audio() const override;
    void set_keep_audio(bool on) override;
    std::string ytdlp_path() const override;
    void set_ytdlp_path(const std::string& path) override;

private:
    mutable QSettings store_{QStringLiteral("Sonora"), QStringLiteral("sonora-ui")};
};

}  // namespace sonora::ui

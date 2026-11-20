// SPDX-License-Identifier: GPL-3.0-or-later
//
// The panel's settings in QSettings: insertPanel/width and
// insertPanel/<kind>/<section> (the same organisation and application as the
// rest of the interface).
#pragma once

#include <QSettings>

#include "panel_layout.h"

namespace sonora::ui {

class QSettingsPanelSettings final : public PanelSettings {
public:
    int width() const override;
    void set_width(int width) override;
    bool collapsed(const std::string& kind, const std::string& section) const override;
    void set_collapsed(const std::string& kind, const std::string& section, bool collapsed) override;

private:
    // Kept open: a drag sets the width on every move, and a QSettings opened
    // and closed each time would write the file each time.
    mutable QSettings store_{QStringLiteral("Sonora"), QStringLiteral("sonora-ui")};
};

}  // namespace sonora::ui

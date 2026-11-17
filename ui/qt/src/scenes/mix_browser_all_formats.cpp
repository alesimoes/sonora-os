// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin chooser with "Show all formats" on (ADR-0249): the plugins that
// do not fit the track are listed dimmed, each with its reason, under the
// same group headings as the ones that do.
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-browser-all-formats");
    s.window = QStringLiteral("mix");
    s.setup = [](ShotContext& c) {
        c.inserts.openBrowser(14, 3);
        c.inserts.setShowAllFormats(true);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui

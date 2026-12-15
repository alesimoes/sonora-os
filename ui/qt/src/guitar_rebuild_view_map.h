// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Guitar Rebuild View (ui/guitar_rebuild) as the QVariantMap the window's
// QML reads. A conversion and nothing else: every decision is in the model.
#pragma once

#include <QVariantMap>

#include "sonora/ui_guitar_rebuild/rebuild_view.h"

namespace sonora::ui {

QVariantMap guitar_rebuild_view_map(const ui_guitar_rebuild::View& v);

}  // namespace sonora::ui

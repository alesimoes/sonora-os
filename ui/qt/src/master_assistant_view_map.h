// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant View (ui/master_assistant) as the QVariantMap the
// window's QML reads. A conversion and nothing else: every decision is in the
// model. Tones are "none", "within", "close" or "beyond".
#pragma once

#include <QVariantMap>

#include "sonora/ui_master_assistant/master_view.h"

namespace sonora::ui {

QVariantMap master_assistant_view_map(const ui_master::View& v);

}  // namespace sonora::ui

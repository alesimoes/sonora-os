// SPDX-License-Identifier: GPL-3.0-or-later
//
// The meters and curves a plug-in publishes, as the panel's lists
// (InsertModel::panelMeters, panelCurves). A banded plug-in's per-band gain
// reduction meters and its response curve are drawn by the band strip and
// columns, so they are left out of these lists, never drawn twice.
#pragma once

#include <QVariantList>

#include <string>

#include "sonora/api/messages.h"

namespace sonora::ui {

// `skip_banded`: leave out the meters and the curve the band layout names.
QVariantList panel_meter_list(const api::PluginInfo& plugin, bool skip_banded);
QVariantList panel_curve_list(const api::PluginInfo& plugin, bool skip_banded);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance View (ui/mix_balance) as the QVariantMap the window's QML
// reads. A conversion and nothing else: every decision is in the model.
#pragma once

#include <QVariantMap>

#include "sonora/ui_mix_balance/mix_balance_view.h"

namespace sonora::ui {

QVariantMap mix_balance_view_map(const ui_mix_balance::View& v);

// {key: {text, position, step}} for every cell of every card step, what
// InsertParamCell reads for its value (the keys are "<strip>#<step>:<id>").
QVariantMap mix_balance_values(const ui_mix_balance::View& v);

}  // namespace sonora::ui

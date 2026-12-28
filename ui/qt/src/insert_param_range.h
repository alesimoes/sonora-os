// SPDX-License-Identifier: GPL-3.0-or-later
//
// The part of a parameter's range that is heard as the insert stands. AS
// Channel's EQ type A stops the bands at +-15 dB and Q 2.5 (ADR-0406 section
// 2) while the parameters run to +-18 dB and Q 4 for type B: a panel that drew
// the whole range would show values that do not play.
#pragma once

#include "insert_controller.h"

namespace sonora::ui {

struct ParamInUse {
    api::PluginParam param;  // the catalog's, its range narrowed when `narrowed`
    float value = 0.0f;      // what plays: the stored value, held to that range
    bool narrowed = false;
};

ParamInUse param_in_use(const InsertController& ctl, model::Id insert, const api::PluginInfo& plugin,
                        const api::PluginParam& p);

}  // namespace sonora::ui

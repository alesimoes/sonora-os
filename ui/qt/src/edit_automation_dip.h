// SPDX-License-Identifier: GPL-3.0-or-later
//
// The values of an Automation Dip (ADR-0363) as the dialog and the command's
// argument carry them, in the operator's units. Kept out of edit_controller.h
// so that header does not grow.
#pragma once

#include <string>

#include "sonora/model/model.h"

namespace sonora::ui {

struct DipArgs {
    double db = -3.0;       // negative lowers
    double in_ms = 50.0;
    double out_ms = 50.0;
    model::AutomationParam param = model::AutomationParam::Volume;
};

// "db=-4;in=50;out=50;lane=volume|trim". `db` is required; a missing in,
// out or lane keeps `base`'s. Refuses an unknown key or a value that is not
// a finite number, with the reason in `why`.
bool parse_dip_args(const std::string& text, const DipArgs& base, DipArgs& out, std::string& why);

}  // namespace sonora::ui

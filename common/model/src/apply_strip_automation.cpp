// SPDX-License-Identifier: GPL-3.0-or-later
//
// The automation mode of an aux return and of the Master (ADR-0027 §10).
// SetBusMix, AddBus and SetMonitorBus carry it, as SetMix carries a
// track's; a file reads it through the same checks.
#include "checks.h"

namespace sonora::model::detail {

std::string strip_automation_problem(AutomationMode mode, std::string& where) {
    if (mode > AutomationMode::WriteTrim) {
        where = "automation";
        return "is not an automation mode";
    }
    // Trim rides a strip's volume lane by the fader's movement (ADR-0373
    // §7); a return and the Master play their lanes in the other modes, and
    // a trim mode would promise a write the strip does not make.
    if (mode == AutomationMode::Trim || mode == AutomationMode::WriteTrim) {
        where = "automation";
        return "a trim mode needs a trim lane, which an aux return and the Master do not have";
    }
    return {};
}

}  // namespace sonora::model::detail

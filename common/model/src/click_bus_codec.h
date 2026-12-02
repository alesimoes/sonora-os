// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click strip's JSON (ADR-0354), one spelling for the session file and
// the operation codec: an object written only when the strip is not the
// default, each key only when it says something.
#pragma once

#include <string>

#include "sonora/json/json.h"
#include "sonora/model/click_bus.h"

namespace sonora::model::detail {

// {"gain_db": -12.0, "mute": true, "hardware": 4, "hardware_width": 1}.
json::Value click_bus_value(const ClickBus& c);
// `v` read into `c` (from the default): the refusal, or empty, with `where`
// the key it names, relative to the object.
std::string read_click_bus(const json::Value& v, ClickBus& c, std::string& where);

}  // namespace sonora::model::detail

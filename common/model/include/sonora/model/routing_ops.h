// SPDX-License-Identifier: GPL-3.0-or-later
//
// Direct hardware outputs (ADR-0265): a strip routed to a device output in
// one undo step. Its own header so operations.h does not grow.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/model/model.h"

namespace sonora::model {

// Undoable: routes `strip`, a track with audio or an aux bus that is not
// itself a path, to the device outputs `first` (from 0) over `width` (1 or
// 2) channels, or to the Master when `first` is kNoHardwareOut. It uses the
// path bus already playing on (first, width), an explicit one before an
// implicit one, or makes an implicit one named "Out 8" / "Out 15-16" with the
// session's next id. Any implicit path the strip leaves with nothing using it
// is removed in the same step. Refused when a new bus would pass kMaxBuses.
struct RouteToHardware {
    Id strip = 0;
    std::uint16_t first = kNoHardwareOut;
    std::uint8_t width = 2;
};

// The name an implicit path on (first, width) takes: "Out 8", "Out 15-16".
std::string implicit_path_name(std::uint16_t first, std::uint8_t width);

}  // namespace sonora::model

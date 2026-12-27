// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Punch's parameter table and what an editor draws from it.
#pragma once

#include <cstdint>

#include "sonora/native/processor.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::punch {

// Meter slots, in the order of UiHints::meters.
constexpr std::uint32_t kMeterGr = 0, kMeterIn = 1, kMeterOut = 2;

const Descriptor& descriptor_table() noexcept;
const UiHints& hints_table() noexcept;

}  // namespace sonora::native::punch

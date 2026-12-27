// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Air's parameter table, editor hints and meter slots.
#pragma once

#include <cstdint>

#include "sonora/native/air.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::air {

const Descriptor& descriptor_table() noexcept;
const UiHints& ui_table() noexcept;
constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1;

}  // namespace sonora::native::air

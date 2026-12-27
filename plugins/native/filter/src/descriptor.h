// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sonora/native/processor.h"

namespace sonora::native::ladder {

extern const Descriptor kDescriptor;
extern const UiHints kUiHints;
inline constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1;

}  // namespace sonora::native::ladder

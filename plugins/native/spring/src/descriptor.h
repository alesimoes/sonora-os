// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sonora/native/processor.h"
#include "sonora/native/spring.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::spring {

const Descriptor& descriptor() noexcept;
const UiHints& ui_hints() noexcept;

}  // namespace sonora::native::spring

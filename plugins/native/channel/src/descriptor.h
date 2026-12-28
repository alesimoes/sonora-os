// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sonora/native/channel.h"
#include "sonora/native/processor.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::channel {

const Descriptor& descriptor() noexcept;
const UiHints& ui_hints() noexcept;

}  // namespace sonora::native::channel

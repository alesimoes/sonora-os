// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sonora/native/processor.h"
#include "sonora/native/stereo_lock.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::stereo_lock {

const Descriptor& descriptor() noexcept;
const UiHints& ui_hints() noexcept;

}  // namespace sonora::native::stereo_lock

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Contract file (ADR-0007 §4.2). Human names for the channels of interfaces
// we know, so the input and output pickers say "ADAT 3" and not
// "capture_AUX12". The port names themselves are never changed: natural_less
// and the capture device policy depend on capture_AUX<n>, and a label is
// display only.
//
// The table itself is common/base's sonora/device_channels.h, so the
// interface, which may not include contracts/backend, reads the same one;
// this header keeps the backend's names for it unchanged.
#pragma once

#include "sonora/device_channels.h"

namespace sonora::backend {

using Direction = ::sonora::device::Direction;
using ::sonora::device::channel_label;
using ::sonora::device::is_umc1820;

}  // namespace sonora::backend

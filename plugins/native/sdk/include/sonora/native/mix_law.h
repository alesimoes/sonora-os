// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dry side of a Mix knob for an effect put on an insert (chorus, echo,
// reverb). With the linear crossfade (dry = 1 - mix) the track drops as the
// effect comes in: -2.5 dB at 25 %, -6 dB at 50 %, measured on 2026-12-27.
// Here the dry stays at unity up to 50 % and then falls to nothing at
// 100 %, while the wet keeps gain `mix`: the wet amount at any setting is
// the crossfade's, and 100 % is still the wet alone, for a send.
//
// Only the newer modes use it. A saved mix was balanced against the
// crossfade and keeps it.
#pragma once

#include "sonora/rt.h"

namespace sonora::native {

inline double dry_at_unity(double mix) noexcept SONORA_RT { return mix <= 0.5 ? 1.0 : 2.0 * (1.0 - mix); }

}  // namespace sonora::native

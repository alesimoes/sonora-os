// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which revisions leave the playback plan as it is (ADR-0296): those whose
// every operation changes only values the Track, send and aux atomics
// carry, which PlaybackController::apply_mix() writes without a plan. An
// allow-list: an operation not named in revision_kind.cpp rebuilds, so an
// operation added to the model later is safe until someone proves
// otherwise and lists it.
#pragma once

#include "sonora/model/operations.h"

namespace sonora {

// False for an empty compound, and for any compound with one member that
// is not mix-only.
bool mix_only(const model::Operation& op);
bool mix_only(const model::Member& member);

// A revision the playing plan stays right for: mix-only, or the values of
// an insert, which no plan holds either (bypass, parameters, the saved
// state's name) and which reach the plug-in through PluginHosting::show()
// and the parameter ring. An allow-list too, with the same rule for a
// compound. A bypass click or a knob's release on a session of many
// regions waited for a whole build, and every request after it with it.
bool keeps_plan(const model::Operation& op);
bool keeps_plan(const model::Member& member);

}  // namespace sonora

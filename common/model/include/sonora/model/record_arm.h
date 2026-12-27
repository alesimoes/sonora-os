// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which of the document's tracks may be record-armed, read by the engine's
// arm commands (engine/control may_arm_track) and by the fake engine the UI
// tests run against (contracts/api/testing), so the two refuse alike.
#pragma once

#include <cstddef>
#include <string>

#include "sonora/model/model.h"

namespace sonora::model {

// False for an audio track of more than one channel: an engine track captures
// one input, so the take's file would lack a side and could not be placed on
// the timeline.
bool records_every_channel(const TrackEdit& track);

// Whether display track `track` may be armed. Not a MIDI or instrument track,
// which records no audio in this version (ADR-0014 M-1), and not a
// record-safe one (ADR-0245), and not a stereo one (above); `why` names the track and the reason. A track
// past the document's end may: the engine has tracks the document does not
// yet name, and they record as they always have.
bool may_record_arm(const Snapshot& document, std::size_t track, std::string& why);

}  // namespace sonora::model

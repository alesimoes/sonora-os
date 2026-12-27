// SPDX-License-Identifier: GPL-3.0-or-later
//
// Solo and mute gestures that reach across the tracks and the aux returns at
// once. Each is one submit: the engine applies a compound whole, so no block
// plays with the old solos gone and the new one not there yet.
#pragma once

#include <string>

#include "timeline_document.h"

namespace sonora::ui {

// Exclusive solo (X-OR): `strip`, a track's or a bus's id, is the only one
// soloed. When it already is, its solo comes off, so the same click undoes
// itself. A group is not followed: exclusive means this strip.
bool solo_only(TimelineDocument& doc, model::Id strip, std::string& why);

// Every aux return's solo or mute to `on`.
enum class BusSwitch { Solo, Mute };
bool set_every_bus(TimelineDocument& doc, BusSwitch which, bool on, std::string& why);

// One return's switch flipped, its groups not followed.
bool toggle_bus_alone(TimelineDocument& doc, model::Id bus, BusSwitch which, std::string& why);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the keypad recall and Tab / Ctrl+Tab share with the Memory Locations
// window (ADR-0295). The EditController members that use it are in
// edit_navigation.cpp.
#pragma once

#include "sonora/model/model.h"

namespace sonora::ui {

// The location the window's "#" column shows as `number` (1-based, the
// list's order), or null when there is none. The window's row N is number
// N + 1: both go through this so the key and a click never disagree.
const model::Marker* marker_for_number(const model::MarkerList& list, int number);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Connects the Sync window's model (ADR-0124 amendment of 2026-11-15) to the
// engine link: what the engine implements, the command the picks go out as
// and the LtcSync events read back. main.cpp only calls this once.
#pragma once

#include "ltc_sync_model.h"

namespace sonora::ui {

class ControlAdapter;

void wire_ltc_sync(LtcSyncModel& model, ControlAdapter& engine);

}  // namespace sonora::ui

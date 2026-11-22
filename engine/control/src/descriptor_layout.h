// SPDX-License-Identifier: GPL-3.0-or-later
//
// descriptor.json's "layout" hint (ADR-0308), parsed into a catalog entry's
// PluginBandLayout, and its file slots. Private to descriptor_hints.cpp.
#pragma once

#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/plugin_files.h"
#include "sonora/json/json.h"

namespace sonora {

// The layout `v` declares, or kind None when it is absent, of a kind this
// engine does not know, or malformed: a wrong hint costs the banded panel,
// never the entry. Cross-checks against the entry's parameters, meters and
// curves are band_layout_problem()'s, after the rest of the hints apply.
api::PluginBandLayout parse_layout_hint(const json::Value* v);

// descriptor.json's "files" (ADR-0345): [{"id", "name", "extensions":
// "json,txt"}], each slot's path empty. Empty when absent, or when any slot
// fails api::validate_insert_info(): a wrong list costs the file chooser,
// never the entry.
std::vector<api::PluginFileSlotInfo> parse_file_slots(const json::Value* v);

}  // namespace sonora

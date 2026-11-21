// SPDX-License-Identifier: GPL-3.0-or-later
//
// descriptor.json's "layout" hint (ADR-0308), parsed into a catalog entry's
// PluginBandLayout. Private to descriptor_hints.cpp.
#pragma once

#include "sonora/api/messages.h"
#include "sonora/json/json.h"

namespace sonora {

// The layout `v` declares, or kind None when it is absent, of a kind this
// engine does not know, or malformed: a wrong hint costs the banded panel,
// never the entry. Cross-checks against the entry's parameters, meters and
// curves are band_layout_problem()'s, after the rest of the hints apply.
api::PluginBandLayout parse_layout_hint(const json::Value* v);

}  // namespace sonora

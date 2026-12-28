// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plugin's state:interface save() as the Turtle that
// lilv_state_to_string() writes and lilv_state_new_from_string() reads.
//
// Not lilv_state_to_string() itself: with no directory it warns on stderr
// for every atom:Path property (three lines each, on every save), and our
// states keep paths relative to the session (ADR-0029 §6), which is exactly
// what it calls ambiguous. The text is the same; only the warnings are gone.
#pragma once

#include <lv2/core/lv2.h>
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>

#include <string>

namespace sonora::plugin_host {

// Calls `iface.save()` on `instance` and writes what it stored under the
// subject `state_uri`, applying to `plugin_uri`. Empty on failure, with the
// reason in `error`. Control thread: it allocates.
std::string lv2_state_text(const LV2_State_Interface& iface, LV2_Handle instance, const char* plugin_uri,
                           const char* state_uri, const LV2_Feature* const* features, LV2_URID_Map* map,
                           LV2_URID_Unmap* unmap, std::string& error);

}  // namespace sonora::plugin_host

// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the insert width rule (contracts/api chain_width.h, ADR-0367) needs
// to know of a plug-in, taken from what the scan found: its main audio ports
// and, for a Sonora native bundle, the descriptor's "widen" hint. Control
// thread and scan worker; reads the bundle's descriptor.json.
#pragma once

#include <string>

#include "sonora/api/chain_width.h"
#include "sonora/plugin/probe_record.h"

namespace sonora {

// A Sonora native bundle's descriptor.json (plugins/native/format): at the
// top of an LV2 bundle, in Contents/Resources of a VST3 one. Empty when
// there is none.
std::string bundle_descriptor(const std::string& bundle, bool vst3);

// The descriptor's "widen": true only for a JSON true; absent, another
// value, or a descriptor that does not parse is false, never a refusal.
bool descriptor_widen_hint(const std::string& descriptor_json);

// The record's ports and its bundle's hint. A record with no bundle (not
// installed) has no hint.
api::InsertShape record_shape(const plugin::probe::Record& r);

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which inserts an offline bounce can run (ADR-0305), with no protocol bump.
//
// An insert renders offline unless its plug-in runs real time only. That is
// derived from what the catalog already carries (PluginInfo::bridge, since
// protocol 3), so the engine's bounce check and the interface's Mode choice
// read the same rule from the same entry and cannot disagree: a plug-in
// bridged to Windows under Wine is real time only, because its timing hangs
// on a bridge we cannot drive block by block. Every native kind (LV2, VST3,
// Sonora's own) can. A future real-time-only kind is one more case here.
//
// The engine says it renders inserts offline at all with
// kCapabilityBounceOfflineInserts (bounce.h); without it, a client offers
// Offline only for a session that has no active insert.
#pragma once

#include <string>

#include "sonora/api/messages.h"

namespace sonora::api {

// True when an insert of `p` can be rendered offline. False sets `why` to
// the line an interface shows under the Mode choice, and the engine's
// refusal of mode=offline names the same words.
inline bool plugin_offline_ok(const PluginInfo& p, std::string& why) {
    if (p.bridge != PluginBridge::None) {
        why = "'" + p.name + "' runs in real time only";
        return false;
    }
    return true;
}

}  // namespace sonora::api

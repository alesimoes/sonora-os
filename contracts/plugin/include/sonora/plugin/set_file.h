// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// ============================================================================
//  File slots, HostControl wire 7 (ADR-0345). Owned like host_control.h.
// ============================================================================
//
// contracts/api's plugin.file.set reaches the host that runs the insert as
// SetFile: the instance, the slot id the plug-in declares (native
// FileSlots, ADR-0029) and an absolute path, empty for the plug-in's
// default. The host loads it on its main thread (FileSlots::load, never the
// processing thread, which keeps running on what it had) and answers
// FileSet with the same request and instance: ok, or the plug-in's reason,
// and then the slot holds what it held before. The engine then copies and
// hashes the file into the session (ADR-0029 section 6), as for a state.
//
// Ordering: SetFile only after Loaded, like GetState; before it the host
// exits kHostExitUsage. One outstanding SetFile per instance; the engine
// serialises them. The engine waits kReplyTimeoutMs for FileSet, and past
// it the host is hung (kill, crash path), as for DescribeValue.
//
// A wire 6 host never sees SetFile: it refuses the wire 7 EngineHello and
// the start-up `--version` check has already disabled hosting.
//
// Not on any audio thread; allocates like the rest of HostControl.

#include "sonora/plugin/host_control.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::plugin::control {

// Engine -> host.
struct SetFile {
    uint32_t request = 0;
    uint32_t instance = 0;
    std::string slot;  // non-empty, at most kMaxKeyBytes
    std::string path;  // absolute, at most kMaxPathBytes; empty: the default
};

// Host -> engine, the answer to one SetFile.
struct FileSet {
    uint32_t request = 0;
    uint32_t instance = 0;
    bool ok = false;
    std::string text;  // empty when ok; the reason, at most kMaxTextBytes
};

void encode(const SetFile& m, std::string& out);
void encode(const FileSet& m, std::string& out);
// Refused besides the framing rules of host_control.h: an empty slot, a
// path that is not absolute ("/x", "C:/x", "C:\x"), a NUL in either, and
// FileSet ok with text or not ok without.
bool decode(std::string_view bytes, SetFile& out, std::string& error);
bool decode(std::string_view bytes, FileSet& out, std::string& error);

}  // namespace sonora::plugin::control

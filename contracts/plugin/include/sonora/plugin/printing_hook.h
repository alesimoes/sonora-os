// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a Sonora native bundle learns that its output goes to a file and not to
// a listener (ADR-0389 section 6). LV2 has no offline flag and a real-time
// bounce is not offline to VST3 either, so, as with the response hook
// (response_hook.h), the host executable exports a function and the bundle
// looks it up with dlsym(RTLD_DEFAULT) while it is created. Any other host does
// not export it: the bundle then plays what its parameters say.
//
// The bundle calls it at the start of each run(), on the processing thread.
// The answer is one relaxed atomic load: non-zero while an offline bounce's
// host runs, or a real-time bounce records the live hosts
// (ClockHeader::printing, protocol.h).
//
// Platform-neutral (ADR-0008): a C function type and a symbol name.
#pragma once

#include <cstdint>

namespace sonora::plugin {

extern "C" {
typedef int32_t (*PrintingFn)();
}

inline constexpr const char* kPrintingSymbol = "sonora_host_printing";

}  // namespace sonora::plugin

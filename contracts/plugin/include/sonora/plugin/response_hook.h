// SPDX-License-Identifier: GPL-3.0-or-later
//
// The response-publish hook between the Sonora plugin host and a Sonora
// native bundle (ADR-0272, amendment 2026-11-17). A bundle exports nothing
// but its format's entry points (lv2lint holds it to that), so, as with
// sonora_host_telemetry_take(), the hand-over runs the other way: the host
// executable exports kResponseRegisterSymbol, and a native instance that
// was handed the insert's telemetry block and has a ResponseModel calls it
// from its constructor with a publish function and its own context.
//
// The host's main (control) thread then calls `publish(context, band)` on
// every control pass: never the audio thread. The bundle reads its own
// parameter values, and when they or `band` changed since the last call
// (or on the first call) evaluates the model and writes curve 0 (the sum),
// curve 1 (that band, when band >= 0) and the nodes under curve_seq. The
// call allocates nothing and takes no lock, so a pass costs one comparison
// of the parameter table when nothing changed.
//
// Lifetime: the host owns it. It stops calling before it destroys the
// instance, and accepts a registration only while it is instantiating one
// plugin (the first instance of a mono plugin run per channel wins, the
// same one that took the telemetry block).
//
// Platform-neutral (ADR-0008): a C function type and a symbol name.
#pragma once

#include <cstdint>

namespace sonora::plugin {

// What publish() returns.
enum ResponsePublish : int32_t {
    kResponseUnchanged = 0,  // nothing new since the last call: nothing written
    kResponsePublished = 1,  // the curves and nodes were written
    kResponseNone = -1,      // no model, or no block: the host may stop calling
};

extern "C" {
// `band` is the band curve 1 shows, -1 for none.
typedef int32_t (*ResponsePublishFn)(void* context, int32_t band);
// The host's export, looked up by the bundle with dlsym(RTLD_DEFAULT).
typedef void (*ResponseRegisterFn)(void* context, ResponsePublishFn publish);
}

inline constexpr const char* kResponseRegisterSymbol = "sonora_host_response_register";

}  // namespace sonora::plugin

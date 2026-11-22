// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fake trim plug-in and a fake telemetry for the trim panel's tests
// (ADR-0345): what the processor would publish, set by hand, so no engine
// and no window is needed.
#pragma once

#include <cstdio>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/api/messages.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace trim_rig {

inline sonora::api::PluginInfo plugin() { return sonora::api::testing::fake_trim_plugin(); }

// Meters by the fake plug-in's slots: in, out, sat (0..1), trim_rms.
inline sonora::api::PluginTelemetry frame(const std::vector<float>& applied, const std::vector<float>& excess,
                                          float sat = 0.0f, float rms = 1.0f, uint32_t mask = 0xF) {
    sonora::api::PluginTelemetry t;
    t.insert = 7;
    t.meter_mask = mask;
    t.meters = {-12.0f, -11.5f, sat, rms};
    t.curves = {applied, excess};
    return t;
}

inline std::vector<float> flat(float v, std::size_t n = 24) { return std::vector<float>(n, v); }

}  // namespace trim_rig

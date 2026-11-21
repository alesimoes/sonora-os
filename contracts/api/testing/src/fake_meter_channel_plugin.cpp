// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fake's plug-in with channel-labelled meters (ADR-0298): what an
// interface develops the L/R/M meter labels against.
#include "sonora/api/fake_engine.h"

namespace sonora::api::testing {

PluginInfo fake_meter_channel_plugin() {
    PluginInfo p;
    p.format = PluginFormat::Lv2;
    p.id = "urn:sonora:fake:stereo-meters";
    p.name = "Fake Stereo Meters";
    p.vendor = "Sonora";
    p.version = "1.0.0";
    p.categories = {"Dynamics"};
    p.inputs = p.outputs = 2;
    PluginParam threshold;
    threshold.key = "threshold";
    threshold.name = "Threshold";
    threshold.min = -60.0f;
    threshold.max = 0.0f;
    threshold.default_value = -20.0f;
    threshold.flags = kParamAutomatable;
    threshold.unit = "dB";
    p.params.push_back(threshold);
    const auto in = static_cast<uint32_t>(PluginMeterKind::InputLevel);
    const auto out = static_cast<uint32_t>(PluginMeterKind::OutputLevel);
    const auto gr = static_cast<uint32_t>(PluginMeterKind::GainReduction);
    p.meters = {
        {0, "in_l", "Input", "dB", in, -60.0f, 6.0f, static_cast<uint32_t>(MeterChannel::Left)},
        {1, "in_r", "Input", "dB", in, -60.0f, 6.0f, static_cast<uint32_t>(MeterChannel::Right)},
        {2, "out", "Output", "dB", out, -60.0f, 6.0f, static_cast<uint32_t>(MeterChannel::Mono)},
        {3, "gr", "Gain reduction", "dB", gr, 0.0f, 24.0f,
         static_cast<uint32_t>(MeterChannel::Unspecified)},
    };
    return p;
}

}  // namespace sonora::api::testing

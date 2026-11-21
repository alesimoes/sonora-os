// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fake's banded plug-in (ADR-0308): what an interface develops the
// banded panel against without the native multiband bundle.
#include <string>

#include "sonora/api/fake_engine.h"

namespace sonora::api::testing {

namespace {

PluginParam make_param(uint32_t index, std::string key, std::string name, float min, float max,
                       float def, std::string unit, uint32_t steps = 0) {
    PluginParam p;
    p.index = index;
    p.key = std::move(key);
    p.name = std::move(name);
    p.min = min;
    p.max = max;
    p.default_value = def;
    p.flags = kParamAutomatable;
    p.unit = std::move(unit);
    p.steps = steps;
    return p;
}

}  // namespace

PluginInfo fake_band_plugin() {
    PluginInfo p;
    p.format = PluginFormat::Lv2;
    p.id = "urn:sonora:fake:multiband";
    p.name = "Fake Multiband";
    p.vendor = "Sonora";
    p.version = "1.0.0";
    p.categories = {"Dynamics"};
    p.inputs = p.outputs = 2;
    PluginParam bands = make_param(0, "bands", "Bands", 0.0f, 1.0f, 1.0f, "", 2);
    bands.flags |= kParamEnum;
    bands.labels = {"3 bands", "4 bands"};
    p.params.push_back(bands);
    const float defaults[] = {150.0f, 1000.0f, 5000.0f};
    for (uint32_t i = 0; i < 3; ++i) {
        const std::string n = std::to_string(i + 1);
        p.params.push_back(make_param(uint32_t(p.params.size()), "x" + n, "Crossover " + n, 40.0f,
                                      16000.0f, defaults[i], "Hz"));
    }
    for (uint32_t b = 1; b <= 4; ++b) {
        const std::string n = std::to_string(b);
        p.params.push_back(make_param(uint32_t(p.params.size()), "b" + n + "_thr",
                                      "Band " + n + " threshold", -60.0f, 0.0f, -20.0f, "dB"));
        p.meters.push_back({b - 1, "b" + n + "_gr", "Band " + n + " reduction", "dB",
                            static_cast<uint32_t>(PluginMeterKind::Other), 0.0f, 24.0f});
    }
    p.curves = {{0, "response", "Response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -24.0f, 0.0f}};
    PluginBandLayout& l = p.layout;
    l.kind = static_cast<uint32_t>(PluginLayoutKind::Bands);
    l.count_param = "bands";
    l.count_base = 3;
    l.crossovers = {"x1", "x2", "x3"};
    l.prefixes = {"b1", "b2", "b3", "b4"};
    l.gr_meters = {"b1_gr", "b2_gr", "b3_gr", "b4_gr"};
    l.names = {{3, {"LOW", "MID", "HIGH"}}, {4, {"LOW", "LOW-MID", "HIGH-MID", "HIGH"}}};
    l.curve = "response";
    return p;
}

}  // namespace sonora::api::testing

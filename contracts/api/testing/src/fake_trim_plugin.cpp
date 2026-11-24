// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fake's trim plug-in (ADR-0345): what an interface develops the trim
// panel against without the native Tonal Trim bundle. Its keys are the
// native processor's (depth, range, low, high, target).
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

PluginMeterInfo make_meter(uint32_t slot, std::string id, std::string name, std::string unit,
                           float min, float max) {
    return {slot, std::move(id), std::move(name), std::move(unit),
            static_cast<uint32_t>(PluginMeterKind::Other), min, max};
}

}  // namespace

PluginInfo fake_trim_plugin() {
    PluginInfo p;
    p.format = PluginFormat::Lv2;
    p.id = "urn:sonora:fake:trim";
    p.name = "Fake Trim";
    p.vendor = "Sonora";
    p.version = "1.0.0";
    p.categories = {"EQ"};
    p.inputs = p.outputs = 2;
    p.params.push_back(make_param(0, "depth", "Depth", 0.0f, 100.0f, 50.0f, "%"));
    p.params.push_back(make_param(1, "range", "Range", 0.0f, 12.0f, 6.0f, "dB"));
    p.params.push_back(make_param(2, "low", "Low", 20.0f, 500.0f, 40.0f, "Hz"));
    p.params.push_back(make_param(3, "high", "High", 2000.0f, 20000.0f, 16000.0f, "Hz"));
    PluginParam target = make_param(4, "target", "Target", 0.0f, 3.0f, 0.0f, "", 4);
    target.flags |= kParamEnum;
    target.labels = {"Neutral", "Warm", "Open", "File"};
    p.params.push_back(target);
    p.meters = {make_meter(0, "in", "In", "dB", -60.0f, 0.0f),
                make_meter(1, "out", "Out", "dB", -60.0f, 0.0f),
                make_meter(2, "sat", "Saturation", "", 0.0f, 1.0f),
                make_meter(3, "trim_rms", "Trim RMS", "dB", 0.0f, 12.0f)};
    p.curves = {{0, "applied", "Applied", "Hz", "dB", 24, true, 20.0f, 20000.0f, -12.0f, 12.0f},
                {1, "excess", "Excess", "Hz", "dB", 24, true, 20.0f, 20000.0f, 0.0f, 12.0f}};
    PluginBandLayout& l = p.layout;
    l.kind = static_cast<uint32_t>(PluginLayoutKind::BandTrim);
    PluginTrimLayout& t = l.trim;
    t.depth_param = "depth";
    t.range_param = "range";
    t.low_param = "low";
    t.high_param = "high";
    t.applied_curve = "applied";
    t.excess_curve = "excess";
    t.sat_meter = "sat";
    t.rms_meter = "trim_rms";
    t.bars = 24;
    t.target_slot = "target";
    return p;
}

InsertInfo fake_trim_insert_files(uint64_t insert) {
    InsertInfo info;
    info.insert = insert;
    info.files = {{"target", "Target curve", {"json"}, ""}};
    return info;
}

}  // namespace sonora::api::testing

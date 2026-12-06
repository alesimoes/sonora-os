// SPDX-License-Identifier: GPL-3.0-or-later
//
// The trim panel layout (ADR-0345, protocol 113): PluginLayoutKind::BandTrim,
// a corrective EQ that shows a row of per-band trim bars, the curve it
// applied, the excess it found, a saturation lamp and a target file. It is
// data, like Bands (ADR-0308): the interface never tests a plug-in id, so a
// third-party plug-in declaring the same keys gets the same panel.
//
// Every field names something the same PluginInfo declares: a parameter
// key, a curve id or a meter id. The target is a file slot id
// (api/plugin_files.h), checked only for shape here: the slots of a running
// insert are read with plugin.file.get, not in the catalog. The engine drops
// a hint that fails trim_layout_problem() (descriptor_hints.cpp), and the
// wire decoder refuses it, so a wrong hint costs the trim panel, never the
// plug-in.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::api {

struct PluginInfo;

// 24 bands is what the native Tonal Trim publishes; 32 leaves room for a
// finer analyser without a protocol bump.
constexpr uint32_t kMaxTrimBars = 32;

struct PluginTrimLayout {
    // PluginParam::key of the controls the panel places itself.
    std::string depth_param;
    std::string range_param;
    std::string low_param;    // lowest corrected frequency
    std::string high_param;   // highest corrected frequency
    std::string ceiling_param;  // optional: empty, no ceiling control
    // PluginCurveInfo::id of what was applied and of what was found in
    // excess, both drawn over the bars.
    std::string applied_curve;
    std::string excess_curve;
    // PluginMeterInfo::id of the saturation lamp and of the trim's RMS. The
    // saturation one is optional: empty, the host counts the bands at Range
    // from the applied curve and the range parameter.
    std::string sat_meter;
    std::string rms_meter;
    uint32_t bars = 0;        // 1..kMaxTrimBars
    std::string target_slot;  // the file slot id of the target curve

    bool empty() const {
        return depth_param.empty() && range_param.empty() && low_param.empty() &&
               high_param.empty() && ceiling_param.empty() && applied_curve.empty() &&
               excess_curve.empty() && sat_meter.empty() && rms_meter.empty() && bars == 0 &&
               target_slot.empty();
    }
};

// Empty when `p.layout.trim` is consistent with the rest of `p` for kind
// BandTrim, else what is wrong, in words (without the plug-in's name, which
// band_layout_problem() adds).
std::string trim_layout_problem(const PluginInfo& p);

}  // namespace sonora::api

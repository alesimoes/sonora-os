// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's panel layout hint (ADR-0308, protocol 107): data that tells an
// editor how to arrange a plug-in's parameters beyond sections and widgets.
// Bands is a multiband processor's columns: which
// parameter picks how many bands are active, which parameters are the
// crossovers between them, the parameter-key prefix and gain-reduction
// meter of each band, and the name each band takes for each band count.
// BandTrim (ADR-0345, protocol 113) is a corrective EQ's trim bars, its
// fields in `trim` (api/plugin_trim_layout.h).
//
// The interface never tests a plug-in id: any plug-in that declares Bands
// gets the banded panel, and one that declares None (every plug-in before
// 107, every third-party one) gets the generic panel. The engine drops a
// hint it cannot check (descriptor_hints.cpp) rather than refuse the entry,
// so a wrong hint costs the banded view, never the plug-in.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/plugin_trim_layout.h"

namespace sonora::api {

struct PluginInfo;

// Append-only.
enum class PluginLayoutKind : uint32_t { None = 0, Bands = 1, BandTrim = 2 };
constexpr uint32_t kLastLayoutKind = static_cast<uint32_t>(PluginLayoutKind::BandTrim);

constexpr std::size_t kMaxLayoutBands = 8;

// The names of the bands when `count` of them are active, lowest first
// ("LOW", "MID", "HIGH").
struct PluginBandNames {
    uint32_t count = 0;
    std::vector<std::string> names;  // exactly `count`
};

struct PluginBandLayout {
    uint32_t kind = 0;  // PluginLayoutKind; every field below is empty for None
    // Fields from count_param to curve are Bands' and empty for any other
    // kind; `trim` is BandTrim's and empty for any other.
    // PluginParam::key of the band-count choice: its step n means
    // count_base + n bands active. Empty: every band is always active.
    std::string count_param;
    uint32_t count_base = 0;
    // PluginParam::key of each crossover, lowest first: bands - 1 of them.
    std::vector<std::string> crossovers;
    // Per band, lowest first: the key prefix of its parameters ("b1" for
    // "b1_thr"). Its size is the most bands the plug-in has.
    std::vector<std::string> prefixes;
    // Per band, PluginMeterInfo::id of its gain reduction; empty: none.
    std::vector<std::string> gr_meters;
    std::vector<PluginBandNames> names;  // one per band count it names
    std::string curve;  // PluginCurveInfo::id drawn behind the strip; may be empty
    PluginTrimLayout trim;
};

// Empty when `p.layout` is consistent with the rest of the entry, else what
// is wrong, in words: a kind this version does not define, a key no
// parameter has, a meter or curve the plug-in does not publish, counts that
// disagree. The wire decoder refuses with these words; the descriptor
// parser drops the hint.
std::string band_layout_problem(const PluginInfo& p);

}  // namespace sonora::api

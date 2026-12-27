// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/audition_params.h"

namespace sonora::model {

namespace {

// The model loads no plug-in, so these are constants (as tuner_vst3.h). The
// EQ's table is append-only (ADR-0011 section 2.4), so they never move; the
// EQ's own suite pins the indices (plugins/native/eq/tests/suite_bands.cpp).
constexpr std::string_view kEqUris[] = {"urn:sonora:native:eq", "urn:sonora:native:eq-mono"};
// DPF's class id with the plug-in words "SNeq" and "SMeq".
constexpr std::string_view kEqClasses[] = {"2046504473616C6371654E5361726E53", "2046504473616C6371654D5361726E53"};

struct ListenKey {
    std::string_view symbol;    // LV2
    std::string_view param_id;  // VST3: the table index plus one
};
constexpr ListenKey kEqListen[] = {
    {"low_shelf_listen", "40"}, {"high_shelf_listen", "47"}, {"bell1_listen", "54"}, {"bell2_listen", "61"},
    {"bell3_listen", "68"},     {"bell4_listen", "75"},      {"hpf_listen", "77"},   {"lpf_listen", "79"},
};

bool is_eq(const PluginRef& plugin) {
    if (plugin.format == PluginFormat::Lv2) return plugin.id == kEqUris[0] || plugin.id == kEqUris[1];
    return plugin.format == PluginFormat::Vst3 && (plugin.id == kEqClasses[0] || plugin.id == kEqClasses[1]);
}

}  // namespace

bool is_audition_param(const PluginRef& plugin, std::string_view key) {
    if (!is_eq(plugin)) return false;
    for (const ListenKey& k : kEqListen) {
        if (key == (plugin.format == PluginFormat::Lv2 ? k.symbol : k.param_id)) return true;
    }
    return false;
}

}  // namespace sonora::model

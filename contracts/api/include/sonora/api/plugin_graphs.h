// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plugin editor's live graphs on the wire (ADR-0272, protocol 95). The
// curves and meters ride PluginTelemetry as before (ADR-0057); what this
// adds is the spectrum, which costs the plugin a copy per block, so it is
// computed only for an insert a client watches:
//
//   Command  "plugin.graph.watch"    argument: the insert's model id, in
//                                    decimal. From then on its
//                                    PluginTelemetry carries spectrum_pre and
//                                    spectrum_post (once a window of audio
//                                    has passed and the plugin feeds its
//                                    spectrum tap; a plugin without one sends
//                                    none).
//   Command  "plugin.graph.unwatch"  the same; the plugin stops copying.
//   Capability "plugin.graphs" in Hello::capabilities.
//
// The interface watches while an editor that draws the spectrum is open and
// unwatches when it closes. A session opened forgets every watch of the
// last one. gr_history needs no watch: it is a few bytes, kept per insert
// whose catalog entry says meter 0 is a gain reduction.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::api {

inline constexpr const char* kCapabilityPluginGraphs = "plugin.graphs";
// PluginTelemetry's sections: the spectrum's bins, centred log-spaced from
// kSpectrumMinHz to kSpectrumMaxHz, and the history's length (4 s at
// kTelemetryMaxHz).
inline constexpr uint32_t kSpectrumBins = 96;
inline constexpr float kSpectrumMinHz = 20.0f;
inline constexpr float kSpectrumMaxHz = 20000.0f;
inline constexpr uint32_t kGrHistoryPoints = 120;
inline constexpr uint32_t kMaxGraphNodes = 16;
inline constexpr const char* kCommandWatchPluginGraph = "plugin.graph.watch";
inline constexpr const char* kCommandUnwatchPluginGraph = "plugin.graph.unwatch";

// The argument both commands take; false with the reason for anything but
// a decimal id above 0.
inline bool parse_graph_insert(const std::string& argument, uint64_t& insert, std::string& why) {
    const std::string refused = "a plugin graph command takes an insert id, not \"" + argument + "\"";
    if (argument.empty() || argument.size() > 20) {
        why = refused;
        return false;
    }
    uint64_t v = 0;
    for (char c : argument) {
        if (c < '0' || c > '9') {
            why = refused;
            return false;
        }
        const uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (UINT64_MAX - d) / 10) {
            why = "an insert id past 64 bits";
            return false;
        }
        v = v * 10 + d;
    }
    if (v == 0) {
        why = "0 is not an insert id";
        return false;
    }
    insert = v;
    return true;
}

}  // namespace sonora::api

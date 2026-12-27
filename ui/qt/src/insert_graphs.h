// SPDX-License-Identifier: GPL-3.0-or-later
//
// What an insert's graphs need from the catalog and from the engine
// (ADR-0272, docs/design/response-graphs.md), with no Qt so it is tested
// without a window:
//   - which curve of a plugin is a frequency response, a transfer curve (with
//     harmonics beside it), an LFO shape or the decay of echoes;
//   - the bands an EQ's response is made of, found by the parameter names
//     the plugin gives them (<band>_freq, _gain, _q, _on or _bypass; the
//     wire carries no node list, the parameters are the nodes);
//   - the threshold and knee parameters of a dynamics plugin;
//   - the plugin.graph.watch / unwatch lifecycle of the spectrum.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/command.h"

namespace sonora::ui {

enum class GraphKind { None, Frequency, Transfer, Shape, Decay };

// The curve the panel draws as its main graph, null when the plugin
// publishes none of a kind the views know.
const api::PluginCurveInfo* graph_curve(const api::PluginInfo& plugin, GraphKind& kind);

// The curve drawn beside the main one (ADR-0272, slice D): the harmonics bars
// next to a transfer curve, the right channel's LFO or echoes next to the
// left's. Null when the plugin declares none.
const api::PluginCurveInfo* graph_aux_curve(const api::PluginInfo& plugin, GraphKind kind,
                                            const api::PluginCurveInfo& main);

// One draggable band. Pointers are into the catalog entry passed to
// graph_bands() and are valid until the catalog is replaced.
struct GraphBand {
    int number = 0;    // 1-based, in the order the plugin lists them
    std::string id;    // the key prefix ("bell1")
    std::string name;  // what the plugin calls it: the section of its switch or frequency
    const api::PluginParam* freq = nullptr;
    const api::PluginParam* gain = nullptr;    // null: a filter, pinned to 0 dB
    const api::PluginParam* q = nullptr;
    const api::PluginParam* on = nullptr;      // off bypasses the band
    const api::PluginParam* bypass = nullptr;  // on bypasses the band
    // From the plugin's own nodes (PluginTelemetry::nodes): `active` is the
    // plugin's word on whether the band is in, and `on` is only the switch a
    // double-click flips, whatever its sense.
    bool from_wire = false;
    bool active = true;
};

// The bands whose parameters name `curve_id` as their curve_source and have
// a frequency; a band with no frequency has nothing to drag.
std::vector<GraphBand> graph_bands(const api::PluginInfo& plugin, const std::string& curve_id);

// What a band's node is lettered with on the graph: the initials of its name
// ("High-pass" HP, "Low shelf" LS, "Bell 2" B2), at most three characters, so
// the point on the curve names its band instead of a running number that is
// not the band's own (Bell 1 was node 5). A name with nothing to print: the number.
std::string band_tag(const std::string& name, int number);

// True when the band's switch parameters say "bypassed".
bool band_bypassed(const GraphBand& band, float on_value, float bypass_value);

// The bands the plugin's response model publishes (ADR-0272 amendment),
// band nodes with a horizontal parameter, numbered in wire order. Empty when
// the frame carries none; the caller then falls back to graph_bands().
std::vector<GraphBand> graph_bands_from_nodes(const api::PluginInfo& plugin,
                                              const std::vector<api::PluginGraphNode>& nodes);

struct GraphThreshold {
    const api::PluginParam* threshold = nullptr;
    const api::PluginParam* knee = nullptr;
};
// A dB parameter keyed or named "threshold"; its "knee", when there is one.
GraphThreshold graph_threshold(const api::PluginInfo& plugin);
// From a threshold or ceiling node and a knee node; `threshold` stays null
// when the frame carries neither, and the caller falls back.
GraphThreshold graph_threshold_from_nodes(const api::PluginInfo& plugin,
                                          const std::vector<api::PluginGraphNode>& nodes);

// A threshold dragged to `db`, snapped to 0.5 dB (0.1 with `fine`) and
// clamped to the parameter's range.
float snap_threshold(const api::PluginParam& p, float db, bool fine);

// Keeps the engine computing the spectrum of one insert at a time: the one
// whose editor is visible. A new connection is another engine run that has
// forgotten every watch, so it is sent again.
class GraphWatch {
public:
    using Sender = std::function<uint64_t(const std::string& command, const CommandContext& ctx)>;
    using Capability = std::function<bool()>;

    void set_link(Sender send, Capability available);
    // `insert` 0: nothing is wanted. Sends unwatch for the insert left and
    // watch for the one reached.
    void want(uint64_t insert);
    void link_replaced();
    uint64_t watching() const { return sent_; }

private:
    void send(const char* command, uint64_t insert);

    Sender send_;
    Capability available_;
    uint64_t wanted_ = 0;
    uint64_t sent_ = 0;
};

}  // namespace sonora::ui

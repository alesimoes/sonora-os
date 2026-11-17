// SPDX-License-Identifier: GPL-3.0-or-later
//
// plugin.graph.watch and plugin.graph.unwatch (ADR-0272, protocol 95), on
// the control thread: which inserts' spectra forward_telemetry computes.
// Nothing here reaches an audio thread; the plugin learns of a watch from
// the spectrum_wanted word forward_telemetry writes into its block.
#include <string>

#include "sonora/api/plugin_graphs.h"
#include "sonora/engine_control_server.h"

namespace sonora {

void EngineControlServer::install_graph_commands() {
    for (const char* id : {api::kCommandWatchPluginGraph, api::kCommandUnwatchPluginGraph}) {
        const bool on = std::string(id) == api::kCommandWatchPluginGraph;
        registry_.install(id, ExplainingHandler([this, on](const CommandContext& ctx, std::string& why) {
                              uint64_t insert = 0;
                              if (!api::parse_graph_insert(ctx.argument, insert, why)) return false;
                              plugin_graphs_.watch(insert, on);
                              return true;
                          }));
    }
}

}  // namespace sonora

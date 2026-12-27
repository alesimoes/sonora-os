// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/insert_latency.h"

#include "plugin_hosting_internal.h"
#include "sonora/platform/process.h"  // HostRegistry destroys its children here
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_hosting.h"

namespace sonora {

std::optional<uint32_t> insert_latency(const plugin::control::Loaded& loaded, uint32_t chain_now,
                                       std::size_t instance) {
    if (instance >= loaded.instances.size()) return std::nullopt;
    const uint32_t own = loaded.instances[instance].latency_frames;
    if (chain_now == loaded.latency_frames) return own;
    if (loaded.instances.size() != 1 || loaded.latency_frames < own) return std::nullopt;
    const uint32_t host = loaded.latency_frames - own;
    if (chain_now < host) return std::nullopt;
    return chain_now - host;
}

uint32_t PluginHosting::insert_latency(model::Id insert) const {
    for (const auto& [strip, c] : chains_) {
        if (!c->running || c->running->down() || c->running->host() == nullptr) continue;
        for (std::size_t i = 0; i < c->running_spec.size(); ++i) {
            if (c->running_spec[i].insert != insert) continue;
            return sonora::insert_latency(c->running->host()->loaded(), c->running->latency_frames(), i)
                .value_or(0);
        }
    }
    return 0;
}

}  // namespace sonora

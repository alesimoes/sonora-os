// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce_offline_inserts.h"

#include "sonora/api/bounce_offline.h"
#include "sonora/model/insert_strips.h"

namespace sonora {

std::string render_host_id(const model::PluginRef& plugin) {
    return plugin.format == model::PluginFormat::Vst3 ? "vst3:" + plugin.id : plugin.id;
}

bool any_active_insert(const model::Snapshot& s) {
    // A return's chain and the Master's play through a host too (ADR-0244).
    for (const auto& strip : model::insert_chain_strips(*s.edit)) {
        for (const model::Insert& i : strip->inserts)
            if (i.active) return true;
    }
    return false;
}

std::string offline_inserts_problem(const model::Snapshot& snapshot, const OfflineInsertsEnv* env) {
    if (!any_active_insert(snapshot)) return {};
    if (env == nullptr) {
        return "offline bounce cannot run plug-in inserts: plug-in hosting is not available; "
               "bounce in real time instead";
    }
    for (const auto& strip : model::insert_chain_strips(*snapshot.edit)) {
        for (const model::Insert& i : strip->inserts) {
            if (!i.active || !env->info) continue;
            const api::PluginInfo* p = env->info(i.plugin);
            std::string why;
            if (p != nullptr && !api::plugin_offline_ok(*p, why)) return why;
        }
    }
    return {};
}

api::BounceMode choose_bounce_mode(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                                   const OfflineInsertsEnv* env, std::string& reason) {
    reason.clear();
    if (opts.mode != api::BounceMode::Offline || env == nullptr) return opts.mode;
    const std::string why = offline_inserts_problem(snapshot, env);
    if (why.empty()) return api::BounceMode::Offline;
    reason = "bouncing in real time: " + why;
    return api::BounceMode::RealTime;
}

}  // namespace sonora

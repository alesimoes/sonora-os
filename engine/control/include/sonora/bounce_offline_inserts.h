// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the offline bounce needs to run plug-in inserts (ADR-0305), and the
// rule that says whether it can: the engine's half of
// mix.bounce.offline_inserts.
//
// The control server fills an OfflineInsertsEnv when plug-in hosting is up
// (the scan catalog, the host binary, the live block size) and hands it to
// the bounce, which spawns its own hosts in render mode on its own thread.
// Without one, an offline bounce with an active insert is refused, as it
// was before ADR-0305. Tests fill it with in-process fakes.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "sonora/api/bounce.h"
#include "sonora/api/messages.h"
#include "sonora/model/model.h"
#include "sonora/plugin/probe_record.h"
#include "sonora/render_host.h"

namespace sonora {

struct OfflineInsertsEnv {
    // The live engine's block (the backend's period): the render hosts and
    // the render session use it, so the plan's PDC is playback's.
    uint32_t block_frames = 128;
    // The scan's record of a plug-in at a chain width (host id as
    // plugin_client takes it, "vst3:<id>" or the LV2 URI), or null.
    std::function<const plugin::probe::Record*(const std::string& host_id, uint16_t channels)> record;
    // The catalog entry an interface reads, or null when it has none: what
    // api::plugin_offline_ok() decides from.
    std::function<const api::PluginInfo*(const model::PluginRef& plugin)> info;
    // One per bounce, on the bounce's thread (a host dies with the thread
    // that started it). Null with `error` when hosting cannot start.
    std::function<std::unique_ptr<RenderHostFactory>(uint32_t sample_rate, uint32_t block_frames,
                                                     std::string& error)>
        make_factory;
    // The bounce thread's clock and sleep.
    std::shared_ptr<RenderTiming> timing;
};

// "vst3:<class id>" or the LV2 URI: how the host and the scan name it.
std::string render_host_id(const model::PluginRef& plugin);

bool any_active_insert(const model::Snapshot& snapshot);

// Empty when an offline bounce of `snapshot` can run every active insert
// (or there is none); otherwise the reason, which names the insert: no
// hosting (`env` null), or a plug-in that runs in real time only
// (api::plugin_offline_ok's words).
std::string offline_inserts_problem(const model::Snapshot& snapshot, const OfflineInsertsEnv* env);

// The mode a mix.bounce runs in. Offline stays offline when its inserts
// can render offline; it falls back to real time, with `reason` saying
// why, when one runs in real time only. Every other case is `opts.mode`
// with `reason` empty (an offline bounce with no hosting is refused later,
// by bounce_check, with its reason).
api::BounceMode choose_bounce_mode(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                                   const OfflineInsertsEnv* env, std::string& reason);

}  // namespace sonora

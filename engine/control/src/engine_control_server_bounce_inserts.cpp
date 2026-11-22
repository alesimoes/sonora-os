// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the offline bounce runs plug-in inserts with (ADR-0305): the scan
// catalog as it is now (immutable, shared with the bounce's thread), the
// host binary and the live block. Built when a bounce starts; the bounce
// spawns its own render hosts from it on its own thread.
#include <memory>
#include <string>

#include "sonora/audio_backend.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/engine_control_server.h"
#include "sonora/plugin_scanner.h"
#include "sonora/render_host_process.h"
#include "sonora/session.h"

namespace sonora {

std::shared_ptr<const OfflineInsertsEnv> EngineControlServer::offline_inserts_env() const {
    if (!hosting_ || !hosting_->ok() || !scanner_) return nullptr;
    const uint32_t frames = audio_ != nullptr ? audio_->buffer_frames() : opts_.plugin_block_frames;
    if (frames == 0) return nullptr;
    auto env = std::make_shared<OfflineInsertsEnv>();
    env->block_frames = frames;
    const std::shared_ptr<const PluginScanner::Catalog> catalog = scanner_->catalog();
    env->record = [catalog](const std::string& id, uint16_t channels) { return catalog->find(id, channels); };
    env->info = [catalog](const model::PluginRef& p) {
        return catalog->find_plugin(p.format == model::PluginFormat::Vst3 ? api::PluginFormat::Vst3
                                                                          : api::PluginFormat::Lv2,
                                    p.id);
    };
    RenderHostConfig hc;
    hc.host_path = opts_.plugin_host;
    hc.bundles = opts_.plugin_bundles;
    env->make_factory = [hc](uint32_t rate, uint32_t block, std::string& error) {
        return make_render_host_factory(hc, rate, block, error);
    };
    env->timing = steady_render_timing();
    return env;
}

}  // namespace sonora

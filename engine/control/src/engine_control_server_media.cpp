// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove Unused Audio and the session trash (ADR-0358, api/unused_media.h)
// on the control thread: UnusedMediaService does the work, this gives it the
// server's state. The replies carry texts the registry's dispatch would
// clear, so handle() gives the commands here first. Nothing here reaches
// Session::process().
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/unused_media.h"
#include "sonora/elastic/elastic_commands.h"
#include "sonora/engine_control_server.h"
#include "sonora/session.h"
#include "sonora/session_saver.h"
#include "sonora/unused_media_service.h"

namespace sonora {

void EngineControlServer::install_unused_media_commands() {
    for (const char* id :
         {api::kCommandScanUnusedMedia, api::kCommandUnusedMediaPage, api::kCommandRemoveUnusedMedia,
          api::kCommandListSessionTrash, api::kCommandRestoreTrash, api::kCommandPurgeTrash}) {
        // In the registry only so Hello lists them; take_unused_media() answers.
        registry_.install(id, ExplainingHandler([](const CommandContext&, std::string& why) {
                              why = "unused media commands are answered before the registry";
                              return false;
                          }));
    }
    UnusedMediaDeps d;
    d.folder = [this]() {
        const std::shared_ptr<const std::string> f = session_.folder();
        return f ? *f : std::string();
    };
    d.document = [this]() { return document_->current(); };
    d.generation = [this]() { return session_generation_; };
    d.recording = [this]() { return takes_in_flight(); };
    // Anything that writes into Audio Files before a source names the file,
    // or a save that may rewrite the session files being read.
    d.busy = [this]() {
        return saves_in_flight_ > 0 || autosave_in_flight_ || save_as_in_flight_ ||
               (saver_ && saver_->pending() > 0) || consolidate_job_.active() ||
               (render_ && render_->running()) || render_waiting_ ||
               (elastic_ && elastic_->active());
    };
    d.pending_paths = [this]() {
        std::vector<std::string> paths;
        for (const OrphanTake& o : orphans_.takes) paths.push_back(o.path);
        return paths;
    };
    unused_media_ = std::make_unique<UnusedMediaService>(std::move(d));
}

bool EngineControlServer::take_unused_media(ClientId from, const api::CommandRequest& r) {
    if (!unused_media_ || !UnusedMediaService::is_command(r.command)) return false;
    bool ok = false;
    std::string text;
    unused_media_->handle(r.command, r.argument, ok, text);
    reply(from, r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, text);
    return true;
}

}  // namespace sonora

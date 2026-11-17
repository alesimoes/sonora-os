// SPDX-License-Identifier: GPL-3.0-or-later
//
// loop.preview.start and .stop (ADR-0260, protocol 88), on the control
// thread. Apart from engine_control_server.cpp, which is long enough. The
// commands exist only with the voice, so they and the "loop.preview"
// capability come and go together, as FakeEngine has them.
#include <memory>
#include <string>

#include "sonora/api/loop_preview.h"
#include "sonora/engine_control_server.h"
#include "sonora/loop_preview_service.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora {

void EngineControlServer::install_loop_preview_commands() {
    if (opts_.loop_preview_seconds == 0) return;
    loop_preview_ = std::make_unique<LoopPreviewService>(session_.config().sample_rate,
                                                         opts_.loop_preview_seconds);
    session_.set_loop_preview(&loop_preview_->voice());
    registry_.install(api::kCommandStartLoopPreview,
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          // A take recording, starting or counting off: a
                          // take must not be disturbed (ADR-0260 §5).
                          const bool take =
                              session_.transport().state() == TransportState::Recording ||
                              session_.recording_take() != 0 || playback_->record_requested() ||
                              !held_records_.empty();
                          return loop_preview_->start(ctx.argument, take, why);
                      }));
    registry_.install(api::kCommandStopLoopPreview,
                      ExplainingHandler([this](const CommandContext&, std::string&) {
                          loop_preview_->stop(api::LoopPreviewEnd::Stopped);
                          return true;
                      }));
}

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match models at session open (ADR-0323 §2, plan
// ai.tone_match_neural §4): what the operator must know about the models
// the plugin states name, said as held notices, as a missing audio file is
// (ADR-0301). Control thread: reads the session folder, never the audio
// thread's business; the plugin verifies the bytes again when it loads them.
#include <memory>
#include <string>

#include "sonora/engine_control_server.h"
#include "sonora/session.h"
#include "sonora/session_files/tonematch_assets.h"

namespace sonora {

void EngineControlServer::announce_tonematch_assets() {
    const std::shared_ptr<const std::string> folder = session_.folder();
    if (!folder || folder->empty()) return;
    for (std::string& line : session_files::tonematch_open_notices(*folder, document_->current())) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = std::move(line);
        post_event(e);
    }
}

}  // namespace sonora

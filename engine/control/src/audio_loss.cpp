// SPDX-License-Identifier: GPL-3.0-or-later
//
// The backend stopped calling the session: a laptop suspended, a card or the
// audio server gone (ADR-0248, amendment of 2026-12-27). Control thread. The
// take is closed first, so what was captured is a whole file; then the wiring
// layer sets the stream aside and its housekeeping opens one again.
#include <string>

#include "sonora/audio_backend.h"
#include "sonora/engine_control_server.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/state_publisher.h"

namespace sonora {

void EngineControlServer::follow_audio_loss() {
    if (audio_ == nullptr || fatal_said_ || !audio_->fatal()) return;
    const std::string reason = audio_->fatal_reason();
    const bool recording = session_.transport().state() == TransportState::Recording ||
                           session_.recording_take() != 0;
    if (opts_.audio_lost) {
        // As a transport.stop from a client is served.
        release_plays(true);
        playback_->cancel_record();
        std::string why;
        const DispatchResult stopped =
            registry_.dispatch("transport.stop", CommandContext{}, why);
        publisher_->set_take(take_);
        publisher_->set_record_ready(record_ready_);
        follow_transport();
        resolve_records();
        if (opts_.audio_lost()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = "The audio stopped: " + reason + ". ";
            if (recording && stopped == DispatchResult::Ok) {
                e.text += "The take was closed there and what it recorded is kept. ";
            } else if (recording) {
                e.text += "The take failed: " + why + ". ";
            }
            e.text += "The session stays open and plays again once the device is back";
            // A take cut short stays on screen; a stop with nothing recording
            // is news only for who is there.
            if (recording) post_event(e);
            else post_transient(e);
            announce_audio_devices();
            return;
        }
    }
    // Said once; the interface says why and leaves, and the wiring layer
    // closes the take.
    fatal_said_ = true;
    api::EngineEvent e;
    e.kind = api::EventKind::Fatal;
    e.text = reason;
    post_event(e);
}

}  // namespace sonora

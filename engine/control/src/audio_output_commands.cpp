// SPDX-License-Identifier: GPL-3.0-or-later
//
// audio.output.select and the AudioOutput event (ADR-0248, amendment of
// 2026-12-27), on the control thread. The AudioDeviceSwitch moves the links;
// the stream and Session::process() are not touched.
#include <string>

#include "sonora/api/audio_output.h"
#include "sonora/engine_control_server.h"
#include "sonora/session.h"
#include "sonora/switchable_backend.h"

namespace sonora {

void EngineControlServer::install_audio_output_command() {
    registry_.install(api::kCommandSelectAudioOutput,
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          return select_audio_output(ctx.argument, why);
                      }));
}

bool EngineControlServer::select_audio_output(const std::string& device, std::string& why) {
    if (opts_.devices == nullptr || !opts_.devices->chooses_output()) {
        why = "this engine cannot change its output device";
        return false;
    }
    // The player would lose the cue mid-take, and a Bluetooth device coming
    // up can make the server reconfigure the card being recorded.
    if (session_.transport().state() == TransportState::Recording ||
        session_.recording_take() != 0 || session_.takes_closing() || !held_records_.empty()) {
        why = "a take is recording; stop it before changing the output device";
        api::AudioOutputReport r = opts_.devices->output_report();
        r.refused = why;
        const api::EngineEvent e = api::to_event(r);
        audio_output_text_ = e.text;
        post_event(e);
        return false;
    }
    const bool moved = opts_.devices->choose_output(device, why);
    if (moved && opts_.keep_output) {
        std::string unkept;
        if (!opts_.keep_output(device, unkept)) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = "the output device changed, but it is not kept for the next start: " + unkept;
            post_event(e);
        }
    }
    announce_audio_output();
    return moved;
}

void EngineControlServer::announce_audio_output() {
    const api::EngineEvent e = api::to_event(opts_.devices->output_report());
    audio_output_text_ = e.text;
    post_event(e);
    // It carries the outputs' names, which are the new device's.
    announce_audio_devices();
}

void EngineControlServer::follow_audio_output() {
    if (opts_.devices == nullptr || !opts_.devices->chooses_output()) return;
    api::AudioOutputReport r = opts_.devices->output_report();
    if (api::encode_audio_output(r) == audio_output_text_) return;
    // A refusal for a take in progress is the server's own and stays shown
    // until the devices change or the next choice.
    api::AudioOutputReport shown;
    std::string why;
    if (r.refused.empty() && api::decode_audio_output(audio_output_text_, shown, why) &&
        shown.chosen == r.chosen && shown.current == r.current) {
        return;
    }
    announce_audio_output();
}

}  // namespace sonora

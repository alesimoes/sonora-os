// SPDX-License-Identifier: GPL-3.0-or-later
//
// audio.device.list and audio.device.select (ADR-0248, protocol 78), on the
// control thread. Apart from engine_control_server.cpp, which is long
// enough. The switch itself is the AudioDeviceSwitch's (SwitchableBackend):
// it stops one backend before it starts the next, so Session::process()
// never runs on two threads and nothing here reaches it.
#include <string>

#include "sonora/api/audio_device.h"
#include "sonora/api/engine_settings.h"
#include "sonora/api/wire.h"
#include "sonora/engine_control_server.h"
#include "sonora/session.h"
#include "sonora/switchable_backend.h"

namespace sonora {

void EngineControlServer::install_audio_device_commands() {
    registry_.install(api::kCommandListAudioDevices,
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (opts_.devices == nullptr) {
                              why = "this engine cannot change its audio device";
                              return false;
                          }
                          announce_audio_devices();
                          return true;
                      }));
    registry_.install(api::kCommandSelectAudioDevice,
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          return select_audio_device(ctx.argument, why);
                      }));
}

bool EngineControlServer::select_audio_device(const std::string& device, std::string& why) {
    if (opts_.devices == nullptr) {
        why = "this engine cannot change its audio device";
        return false;
    }
    // A take's frames would stop mid-file and its inputs move to other
    // channels; the operator stops first.
    if (session_.transport().state() == TransportState::Recording ||
        session_.recording_take() != 0 || session_.takes_closing() || !held_records_.empty()) {
        why = "a take is recording; stop it before changing the audio device";
        api::AudioDeviceReport r = opts_.devices->report();
        r.refused = why;
        announce_audio_devices(r);
        return false;
    }
    const bool moved = opts_.devices->switch_to(device, why);
    if (moved) {
        if (opts_.device_switched) opts_.device_switched(device);
        // Kept as the Preferences device, so the next start opens it too.
        if (opts_.settings != nullptr) {
            api::EngineSettingsSet set;
            set.settings = opts_.settings->report().settings;
            set.settings.device_id = device;
            api::EngineSettingsReport r = opts_.settings->set(set);
            if (r.refusal != api::SettingsRefusal::None) {
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = "the audio device changed, but it is not kept for the next start: " +
                         r.reason;
                post_transient(e);
            }
            r = opts_.settings->report();
            std::string told;
            api::wire::encode(r, told);
            send(told);
        }
    }
    announce_audio_devices();
    return moved;
}

void EngineControlServer::announce_audio_devices() {
    if (opts_.devices == nullptr) return;
    announce_audio_devices(opts_.devices->report());
}

void EngineControlServer::announce_audio_devices(const api::AudioDeviceReport& r) {
    audio_device_announced_ = r.current;
    const api::EngineEvent e = api::to_event(r);
    audio_device_text_ = e.text;
    post_event(e);
}

void EngineControlServer::follow_audio_device() {
    if (opts_.devices == nullptr) return;
    const std::string in_use = opts_.devices->in_use();
    if (in_use != audio_device_announced_) {
        announce_audio_devices();
        return;
    }
    if (!in_use.empty()) return;
    // With no device in use, the list is what the operator is waiting on: a
    // sound server that came up after the engine (a slow boot with a webcam
    // and an interface), a card plugged in. Announced only when it or the
    // reason changes, so the interface's Preferences fills and opens on its
    // own instead of showing an empty list until Refresh.
    const api::AudioDeviceReport r = opts_.devices->report();
    if (api::encode_audio_devices(r) != audio_device_text_) announce_audio_devices(r);
}

}  // namespace sonora

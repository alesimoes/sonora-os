// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer's greeting: the Hello a client gets on attach, then
// the document, the catalog and every standing event. Apart from
// engine_control_server.cpp, which is long enough.
#include <algorithm>
#include <string>

#include "sonora/api/about.h"
#include "sonora/api/unused_media.h"
#include "sonora/api/audio_device.h"
#include "sonora/api/audio_output.h"
#include "sonora/api/bounce_report.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/device_set.h"
#include "sonora/api/elastic.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/loop_preview.h"
#include "sonora/api/mix_assist.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/plugin_files.h"
#include "sonora/api/pitch_tune.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"
#include "sonora/audio_backend.h"
#include "sonora/api/agent_control.h"
#include "sonora/engine_control_server.h"
#include "sonora/plugin_editors.h"
#include "sonora/plugin_hosting.h"
#include "sonora/session.h"
#include "sonora/switchable_backend.h"

namespace sonora {

void EngineControlServer::greet(ClientId id) {
    Client& client = clients_[id];
    api::Hello hello;
    hello.protocol_version = opts_.protocol_version;
    hello.state_layout_version = opts_.state_layout_version;
    hello.sample_rate = session_.config().sample_rate;
    hello.buffer_frames = audio_ != nullptr ? audio_->buffer_frames() : 0;
    hello.track_count = static_cast<uint32_t>(session_.tracks().size());
    for (const auto& t : session_.tracks()) hello.track_names.push_back(t->name());
    hello.implemented_commands = implemented_;
    // The capture channels the engine started with; track_count is the
    // capacity (ADR-0271).
    hello.input_count = static_cast<uint32_t>(session_.config().document_tracks());
    hello.output_count = opts_.output_count;
    hello.output_names = opts_.output_names;
    hello.output_names.resize(opts_.output_count);
    // session_commands' transport.play reads the range; a server wired
    // without it must not claim it.
    if (std::find(implemented_.begin(), implemented_.end(), "transport.play") !=
        implemented_.end()) {
        hello.capabilities.push_back(api::kCapabilityPlayRange);
    }
    hello.capabilities.push_back(api::kCapabilityBounce);
    hello.capabilities.push_back(api::kCapabilityBounceRange);
    hello.capabilities.push_back(api::kCapabilityRender);
    hello.capabilities.push_back(api::kCapabilityRenderInsert);
    hello.capabilities.push_back(api::kCapabilityStems);
    hello.capabilities.push_back(api::kCapabilityPluginEditor);
    hello.capabilities.push_back(api::kCapabilityPluginGraphs);
    hello.capabilities.push_back(api::kCapabilityBounceSource);
    hello.capabilities.push_back(api::kCapabilityBouncePreFader);
    hello.capabilities.push_back(api::kCapabilityBounceBeforeInsert);
    hello.capabilities.push_back(api::kCapabilityAbout);
    hello.capabilities.push_back(api::kCapabilityUnusedMedia);
    hello.capabilities.push_back(api::kCapabilityBounceDropouts);
    hello.capabilities.push_back(api::kCapabilityStereoCombine);
    hello.capabilities.push_back(api::kCapabilityConsolidateBatch);
    // common/pitch has no optional dependency, so the tune verb is always in (ADR-0360).
    hello.capabilities.push_back(api::kCapabilityPitchTune);
    hello.capabilities.push_back(api::kCapabilityPitchTime);
    if (opts_.device_set != nullptr) hello.capabilities.push_back(api::kCapabilityDeviceSet);
    if (opts_.devices != nullptr) hello.capabilities.push_back(api::kCapabilityAudioDevice);
    if (opts_.devices != nullptr && opts_.devices->chooses_output())
        hello.capabilities.push_back(api::kCapabilityAudioOutput);
    if (opts_.switch_rate) hello.capabilities.push_back(api::kCapabilityEngineRate);
    if (elastic_) hello.capabilities.push_back(api::kCapabilityElastic);
    if (loop_preview_) hello.capabilities.push_back(api::kCapabilityLoopPreview);
    if (mix_assist_) hello.capabilities.push_back(api::kCapabilityMixAssist);
    // ADR-0305: claimed only when an offline bounce can spawn render hosts
    // (offline_inserts_env()'s condition); without hosting the bounce check
    // refuses inserts, and a client must not offer them.
    if (hosting_ && hosting_->ok() && scanner_) hello.capabilities.push_back(api::kCapabilityBounceOfflineInserts);
    if (agent_ && agent_->enabled()) hello.capabilities.push_back(api::kCapabilityAgentControl);
    // With plug-in hosting the file commands are installed (ADR-0345).
    if (registry_.implemented(api::kCommandPluginFileSet))
        hello.capabilities.push_back(api::kCapabilityPluginFiles);
    std::string bytes;
    api::wire::encode(hello, bytes);
    send_to(client, bytes);

    // A replica starts from the whole document and its undo window, so a
    // reconnecting interface undoes and redoes in step with the engine.
    send_snapshot({id});
    send_catalog(client);
    for (const std::string& e : notices_) send_to(client, e);
    for (const auto& [insert, e] : plugin_faults_) send_to(client, e);
    if (hosting_) {
        for (const auto& [insert, text] : hosting_->held_notices()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = text;
            std::string encoded;
            api::wire::encode(e, encoded);
            send_to(client, encoded);
        }
    }
    for (const std::string* e :
         {&session_folder_, &latency_, &inputs_missing_, &take_failed_, &fatal_,
          &recovery_offer_, &bounce_, &render_event_, &consolidate_, &audio_devices_,
          &audio_output_, &ltc_event_, &device_set_event_, &missing_media_, &agent_state_}) {
        if (!e->empty()) send_to(client, *e);
    }
    send_settings_report(client);
    if (editors_) {
        for (const api::EngineEvent& e : editors_->standing()) {
            std::string encoded;
            api::wire::encode(e, encoded);
            send_to(client, encoded);
        }
    }
}

}  // namespace sonora

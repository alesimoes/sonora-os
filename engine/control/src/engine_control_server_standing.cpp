// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer's standing events (the ones a client attaching later
// is sent again) and the installers and announcements that post them: split
// out of engine_control_server.cpp by domain, unchanged.
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>

#include "sonora/active_folder.h"
#include "sonora/device_set_control.h"
#include "sonora/engine_control_server.h"
#include "sonora/ltc_sync_control.h"
#include "sonora/machine_latency.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"

namespace sonora {

namespace {
// Notices replayed to a client that attaches later. A device notice comes
// first and matters most; a flood after it is not worth a restarted
// interface's screen.
constexpr std::size_t kMaxStandingNotices = 32;

}  // namespace

void EngineControlServer::remember(const api::EngineEvent& event, const std::string& bytes) {
    switch (event.kind) {
        case api::EventKind::Notice:
            if (notices_.size() < kMaxStandingNotices) notices_.push_back(bytes);
            break;
        case api::EventKind::PluginFault:
            if (event.text.empty()) {
                plugin_faults_.erase(event.insert);
            } else {
                plugin_faults_[event.insert] = bytes;
            }
            break;
        case api::EventKind::InputsMissing:
            inputs_missing_ = event.text.empty() ? std::string() : bytes;
            break;
        case api::EventKind::TakeFailed:
            take_failed_ = event.text.empty() ? std::string() : bytes;
            break;
        case api::EventKind::Fatal: fatal_ = bytes; break;
        case api::EventKind::RecoveryOffer:
            recovery_offer_ = event.text.empty() ? std::string() : bytes;
            break;
        case api::EventKind::SessionFolder: session_folder_ = bytes; break;
        case api::EventKind::Latency: latency_ = bytes; break;
        case api::EventKind::Bounce: bounce_ = bytes; break;
        case api::EventKind::Consolidate: consolidate_ = bytes; break;
        case api::EventKind::Render: render_event_ = bytes; break;
        // Standing editors are the editor service's (attach()).
        case api::EventKind::PluginEditor: break;
        case api::EventKind::AudioDevices: audio_devices_ = bytes; break;
        case api::EventKind::AudioOutput: audio_output_ = bytes; break;
        case api::EventKind::LtcSync: ltc_event_ = bytes; break;
        case api::EventKind::DeviceSet: device_set_event_ = bytes; break;
        // A standing set (ADR-0301): the latest replaces it, empty clears.
        case api::EventKind::MissingMedia:
            missing_media_ = event.text.empty() ? std::string() : bytes;
            break;
        // Kept for the engine's life: a job that waits for the operator must
        // show its Approve button in an interface that starts after the hold,
        // and one that ended must not look open.
        case api::EventKind::AgentState: agent_state_ = bytes; break;
        // Not standing (ADR-0260): a client attaching later is sent none.
        case api::EventKind::LoopPreviewEnded: break;
    }
}

void EngineControlServer::install_device_set() {
    if (opts_.device_set == nullptr) return;
    DeviceSetControl::Deps deps;
    deps.post = [this](const api::EngineEvent& e) { post_event(e); };
    deps.snapshot = [this]() { return document_->current(); };
    deps.playback = playback_.get();
    device_set_ = std::make_unique<DeviceSetControl>(*opts_.device_set, std::move(deps));
    device_set_->install(registry_);
    device_set_->announce();
}

void EngineControlServer::install_ltc_sync() {
    sync::LtcSyncFormat format;
    format.sample_rate = session_.config().sample_rate;
    format.inputs = static_cast<uint32_t>(session_.tracks().size());
    format.outputs = opts_.output_count;
    LtcSyncControl::Deps deps;
    deps.post = [this](const api::EngineEvent& e) { post_event(e); };
    deps.timecode = [this]() { return document_->current().settings.timecode; };
    ltc_ = std::make_unique<LtcSyncControl>(*this, opts_.ltc_tap, format, std::move(deps));
    ltc_->install(registry_);
    // Off, from the start: an interface shows the Sync window's state
    // without asking.
    ltc_->announce();
}

void EngineControlServer::announce_folder() {
    // Absolute, because a client builds the Save path from it, and Save
    // takes only an absolute path: --dir and the tests may give a relative
    // one.
    std::error_code ec;
    const std::filesystem::path absolute = std::filesystem::absolute(*session_.folder(), ec);
    api::EngineEvent e;
    e.kind = api::EventKind::SessionFolder;
    e.text = ec ? *session_.folder() : absolute.lexically_normal().string();
    e.frame = folder_->free_bytes();
    e.flags = (folder_->untitled() ? api::kFolderUntitled : 0u) |
              (folder_->read_only() ? api::kFolderReadOnly : 0u);
    post_event(e);
}

void EngineControlServer::announce_latency() {
    api::EngineEvent e;
    e.kind = api::EventKind::Latency;
    e.frame = session_.input_latency();
    e.insert = opts_.latency_outputs;
    e.flags = api::latency_flags(latency_source_, latency_status_);
    e.text = latency_text_;
    post_event(e);
}

bool EngineControlServer::latency_fixed(std::string& why) const {
    if (session_.recording_take() != 0 || playback_->record_requested() ||
        !held_records_.empty()) {
        why = "the round trip cannot change during a take; stop the take first";
        return true;
    }
    return false;
}

void EngineControlServer::keep_latency(uint32_t frames, api::LatencySource source) {
    if (opts_.latency_file.empty()) return;
    std::string why;
    if (save_machine_latency(opts_.latency_file, opts_.latency_key, {frames, source}, why)) return;
    api::EngineEvent e;
    e.kind = api::EventKind::Notice;
    e.text = "the round trip is in effect but not kept for the next start: " + why;
    post_event(e);
}

}  // namespace sonora

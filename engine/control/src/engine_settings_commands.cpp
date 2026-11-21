// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineSettingsSet (ADR-0204, protocol 71), on the control thread. Apart
// from engine_control_server.cpp, which is long enough. Nothing here is
// reached from Session::process(): the autosave interval and the backup
// count are the control thread's and the saver thread's own.
#include <chrono>
#include <string>

#include "sonora/active_folder.h"
#include "sonora/api/engine_settings.h"
#include "sonora/api/wire.h"
#include "sonora/engine_control_server.h"
#include "sonora/record_folder.h"
#include "sonora/session_saver.h"

namespace sonora {

namespace {

uint64_t now_ms() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

}  // namespace

void EngineControlServer::handle_settings(ClientId from, const std::string& bytes) {
    api::EngineSettingsSet request;
    std::string error;
    if (!api::wire::decode(bytes, request, error)) {
        refuse(from, "engine settings that do not decode: " + error);
        return;
    }
    api::EngineSettingsReport r;
    if (opts_.settings == nullptr) {
        r.seq = request.seq;
        r.refusal = api::SettingsRefusal::NotStored;
        r.reason = "this engine was started without a preferences file; nothing changed";
        r.settings.autosave_interval_s = static_cast<uint32_t>(opts_.autosave_period_ms / 1000);
        r.settings.backup_count = static_cast<uint32_t>(opts_.backups);
        r.settings.autosave_keep = static_cast<uint32_t>(opts_.autosave_keep);
        r.settings.automatch_ms = session_.config().touch_return_ms;
        r.settings.record_folder = opts_.record_folder;
    } else {
        r = opts_.settings->set(request);
    }

    if (r.refusal == api::SettingsRefusal::None) {
        const uint64_t period_ms = uint64_t{r.settings.autosave_interval_s} * 1000;
        if (period_ms != opts_.autosave_period_ms) {
            opts_.autosave_period_ms = period_ms;
            next_autosave_ms_ = now_ms() + period_ms;
        }
        opts_.backups = r.settings.backup_count;
        saver_->set_backups(opts_.backups);
        opts_.autosave_keep = r.settings.autosave_keep;
        saver_->set_autosave_keep(opts_.autosave_keep);
        // The next new session's folder is made there; the open one stays.
        // The store says when the held folder is not the one in use: still
        // unusable since start-up, or overridden by --sessions for the run
        // until a set changes it (ADR-0204 amendment, 4).
        if ((r.pending & api::kSettingsPendingRecordFolder) == 0) {
            opts_.record_folder = r.settings.record_folder;
        }
    }

    std::string answer;
    api::wire::encode(r, answer);
    send_to(from, answer);
    if (r.refusal != api::SettingsRefusal::None) return;
    // Every other window shows what the engine now holds.
    api::EngineSettingsReport others = r;
    others.seq = 0;
    std::string told;
    api::wire::encode(others, told);
    for (auto& [id, client] : clients_) {
        if (id != from) send_to(client, told);
    }
}

const std::string& EngineControlServer::new_session_root() const {
    return sonora::new_session_root(opts_.record_folder, opts_.sessions_root);
}

std::string EngineControlServer::make_new_session_folder(std::string& why) {
    if (opts_.record_folder.empty()) return ActiveFolder::make_untitled(opts_.sessions_root, why);
    // Checked again: the drive may have gone since the folder was set.
    if (!check_record_folder(opts_.record_folder, why)) return {};
    return ActiveFolder::make_untitled(opts_.record_folder, why, false);
}

void EngineControlServer::send_settings_report(Client& client) {
    if (opts_.settings == nullptr) return;
    std::string bytes;
    api::wire::encode(opts_.settings->report(), bytes);
    send_to(client, bytes);
}

}  // namespace sonora

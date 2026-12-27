// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: opening a session, and what an open take or an orphan holds back.
#include "sonora/engine_control_server.h"
#include "sonora/monitor_section_commands.h"
#include "engine_control_server_internal.h"
#include "sonora/missing_source.h"
#include "sonora/mix_assist_service.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

#include "bounce_range.h"
#include "sonora/active_folder.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/audio_device.h"
#include "sonora/api/autosave_restore.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"
#include "sonora/plugin_telemetry.h"
#include "sonora/audio_backend.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/closed_take.h"
#include "sonora/consolidate_batch.h"
#include "sonora/elastic/elastic_commands.h"
#include "sonora/elastic/library_stretcher.h"
#include "sonora/factory_preset_reader.h"
#include "sonora/ltc_sync_control.h"
#include "sonora/device_set_control.h"
#include "sonora/varispeed_command.h"
#include "sonora/frame_text.h"
#include "sonora/group_arm.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/playback_controller.h"
#include "sonora/revision_kind.h"
#include "sonora/plugin_block_list.h"
#include "sonora/plugin_editors.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"
#include "sonora/sample_edit.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_files/tonematch_assets.h"
#include "sonora/session_saver.h"

namespace sonora {

namespace {

// Whether `dir` is a folder of the sessions root `root`, however either is
// spelled. False with no root.
bool folder_of_root(const std::filesystem::path& dir, const std::string& root) {
    if (root.empty()) return false;
    const auto spelled = [](const std::filesystem::path& p, std::error_code& ec) {
        std::filesystem::path c = std::filesystem::weakly_canonical(p, ec);
        return c.filename().empty() ? c.parent_path() : c;   // a trailing '/'
    };
    std::error_code a, b;
    const std::filesystem::path d = spelled(dir, a);
    const std::filesystem::path r = spelled(root, b);
    return !a && !b && d.parent_path() == r;
}

// A template's plugin states and files, copied into the new session's folder
// so each insert starts from them. Regular files only, never through a link;
// the template is only read.
bool copy_template_state(const std::string& from, const std::string& to, std::string& why) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (const char* sub : {session_files::kPluginStateDir, session_files::kPluginFilesDir}) {
        const fs::path base = fs::path(from) / sub;
        if (!fs::is_directory(fs::symlink_status(base, ec))) continue;
        for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code type;
            if (!fs::is_regular_file(it->symlink_status(type)) || it->path().extension() == ".tmp") continue;
            const fs::path rel = it->path().lexically_relative(from);
            const fs::path dest = fs::path(to) / rel;
            fs::create_directories(dest.parent_path(), type);
            if (!type) fs::copy_file(it->path(), dest, fs::copy_options::skip_existing, type);
            if (type) {
                why = it->path().string() + ": " + type.message();
                return false;
            }
        }
        if (ec) {
            why = base.string() + ": " + ec.message();
            return false;
        }
    }
    // The template's Tone Match models, which its states name (ADR-0323 §2).
    session_files::ToneMatchCopyReport assets;
    return session_files::copy_tonematch_assets(from, to, nullptr, assets, why);
}

}  // namespace

bool EngineControlServer::load(ClientId from, const api::ModelRequest& m, std::string& why,
                               std::vector<std::string>& notices, bool& entered) {
    entered = false;
    const bool discarding = std::exchange(discard_pending_, false);
    restored_at_ms_ = 0;
    std::string file;
    std::string_view bytes;
    api::LoadOptions load_options;
    if (!api::wire::decode_load(m.op, file, bytes, load_options, why)) return false;
    // A template (protocol 54, ADR-0030): its folder is only read; the
    // session lives in a fresh Untitled folder, so nothing recorded, autosaved
    // or half-saved can land beside the template.
    std::string template_folder;
    const std::string_view template_prefix = api::kLoadTemplatePrefix;
    if (file.compare(0, template_prefix.size(), template_prefix) == 0) {
        file.erase(0, template_prefix.size());
        namespace fs = std::filesystem;
        const fs::path t(file);
        std::error_code ec;
        if (new_session_root().empty()) {
            why = "this engine has no sessions folder to make a session from a template in";
            return false;
        }
        if (!t.is_absolute() || t.extension() != ".sonora" || !fs::is_regular_file(t, ec)) {
            why = "there is no template session file at " + file;
            return false;
        }
        template_folder = fs::path(session_files::session_folder_of(file)).lexically_normal().string();
        file.clear();
    }
    const auto l = loads_.find(from);
    model::LoadParts* parts = l != loads_.end() ? l->second.parts.get() : nullptr;
    if (session_.loop_take_running()) {
        // Another document's loop range would move the frozen one
        // (ADR-0016 §1) as a SetSettings would.
        why = "a session cannot be opened while loop record runs; stop first";
        return false;
    }
    // A take belongs to the session it was started in, and closes into that
    // session's folder (ADR-0018 §1, §2): one asked for and waiting on
    // residency would start in the other.
    if (std::string busy = session_.folder_change_refusal(); !busy.empty()) {
        why = "stop recording before opening another session: " + busy;
        return false;
    }
    if (playback_->record_requested()) {
        why = "stop recording before opening another session: a take is about to start";
        return false;
    }
    if (l != loads_.end() && !l->second.refused.empty()) {
        why = l->second.refused;
        return false;
    }
    namespace fs = std::filesystem;
    std::string folder;
    std::string opened_file;
    ActiveFolder::Kind kind = ActiveFolder::Kind::Named;
    // A new session in a fresh Untitled folder; one with nothing in it yet
    // is as good as a new one, and is kept.
    const bool new_folder = file.empty() && !new_session_root().empty() &&
                            (!folder_->fresh() || !template_folder.empty());
    if (!file.empty()) {
        const fs::path p(file);
        std::error_code ec;
        if (!p.is_absolute()) {
            why = "a session is opened by its file's absolute path, not \"" + file + "\"";
            return false;
        }
        if (fs::is_directory(p, ec)) {
            // An unsaved recording (ADR-0018 §3): takes and no session file.
            // Untitled, so its first Save names it.
            for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
                if (it->path().extension() == ".sonora") {
                    why = file + " holds a session file; open " + it->path().string() + " instead";
                    return false;
                }
            }
            // Entered Untitled, the first Save would rename it: only a
            // session folder, never any directory such as ~/Music.
            if (!fs::is_directory(p / "Audio Files", ec) && !folder_of_root(p, opts_.sessions_root) &&
                !(folder_of_root(p, opts_.record_folder) &&
                  ActiveFolder::untitled_name(p.lexically_normal().filename().string()))) {
                why = file + " is not a session folder: it has no \"Audio Files\" folder";
                return false;
            }
            folder = p.lexically_normal().string();
            kind = ActiveFolder::Kind::Untitled;
        } else if (!fs::is_regular_file(p, ec)) {
            why = "there is no session file at " + file;
            return false;
        } else {
            folder = fs::path(session_files::session_folder_of(file)).lexically_normal().string();
            opened_file = p.lexically_normal().string();
        }
    }
    if (!folder.empty() || new_folder) {
        // A Save or a flush's states handed to the saver before this Load
        // write the folder the session is in, which is unlocked once it is
        // left (PR #142 review N3); and their replies go before this one.
        // A flush still reading its states is not written at all
        // (follow_flushes()).
        fence_saver("Finishing the save before opening the session");
    }
    // The new document is made before the folder is entered and kept only
    // if both succeed, so a refusal at either leaves the session as it was.
    // Refused, the old session kept, when the new one's Snapshot could not
    // be sent (Document::load); only the chunk table is left for the worker.
    model::Document next(*document_);
    // ADR-0303: the autosave's document when it is newer; the file's otherwise.
    outdated_autosave_.clear();   // a refused Load may have left one
    restoring_ = load_options.restore_autosave && !opened_file.empty() && load_restoring(next, opened_file);
    if (!restoring_ && !next.load(bytes, session_.config().sample_rate, why, parts, api::wire::kMaxModelBytes)) {
        return false;
    }
    if (new_folder) {
        // Made only now, so a refused document leaves no folder behind.
        folder = make_new_session_folder(why);
        if (folder.empty()) {
            why = "the new session's folder could not be made: " + why;
            return false;
        }
        kind = ActiveFolder::Kind::Untitled;
        if (!template_folder.empty() && !copy_template_state(template_folder, folder, why)) {
            std::error_code ec;
            fs::remove_all(folder, ec);
            why = "the template's plugin states could not be copied: " + why;
            return false;
        }
    }
    if (!folder.empty()) {
        if (!folder_->enter(session_, folder, kind, why, notices)) {
            if (new_folder) {
                std::error_code ec;
                if (!template_folder.empty()) {
                    fs::remove_all(folder, ec);
                } else {
                    fs::remove(fs::path(folder) / "Audio Files", ec);
                    fs::remove(folder, ec);
                }
            }
            why = (new_folder ? "the new session's folder could not be opened: "
                              : "the session's folder could not be opened: ") +
                  why;
            return false;
        }
        entered = true;
    }
    *document_ = std::move(next);
    drop_pass();
    // Per-session: the opened session is not record-ready.
    record_ready_ = false;
    publisher_->set_record_ready(false);
    reset_monitor_section(session_);
    // What the autosave is named after and compared with; a folder or a new
    // session has no file until its first Save.
    session_file_ = opened_file;
    // A Load that stayed in the folder may have opened that very autosave:
    // from now on it is the operator's file, never discarded on leaving.
    folder_->set_untitled_autosave({});
    covered_revision_ = document_->current().revision;
    next_autosave_ms_ = steady_ms_now() + opts_.autosave_period_ms;
    autosave_soon_ = false;
    finish_restoring_load(discarding);
    return true;
}

void EngineControlServer::fence_saver(const char* notice) {
    // What is done already is answered first, so the notice is only for a
    // save still being written.
    follow_saver();
    if (saver_->pending() > 0) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = std::string(notice) + "…";
        post_transient(e);
    }
    saver_->fence();
    follow_saver();
}

bool EngineControlServer::take_open_or_requested() const {
    return session_.recording_take() != 0 || playback_->record_requested();
}

bool EngineControlServer::takes_in_flight() const {
    // takes_closing() covers a punched-out take whose files the disk thread
    // has not closed yet: recording_take() is already 0 for it.
    return session_.recording_take() != 0 || session_.takes_closing() ||
           playback_->record_requested();
}

void EngineControlServer::offer_orphans() {
    orphans_ = find_orphan_takes(document_->current(), *session_.folder());
    if (orphans_.takes.empty()) {
        withdraw_orphans();
        return;
    }
    api::EngineEvent e;
    e.kind = api::EventKind::RecoveryOffer;
    e.frame = orphans_.takes.size();
    e.text = orphans_.text;
    post_event(e);
}

void EngineControlServer::withdraw_orphans() {
    orphans_ = OrphanOffer{};
    if (recovery_offer_.empty()) return;
    api::EngineEvent e;
    e.kind = api::EventKind::RecoveryOffer;
    post_event(e);
}

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: Save, Save As and the autosave.
#include "sonora/engine_control_server.h"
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

bool EngineControlServer::save(ClientId from, const api::ModelRequest& m, std::string& why) {
    SessionSaver::Job job;
    if (!api::wire::decode_save(m.op, job.file, job.bytes, why)) return false;
    job.client = from;
    job.seq = m.seq;
    // An untitled session's first Save names it (ADR-0018 §3): its folder
    // is renamed to the one the Save names, takes and lock with it, before
    // the file is written there. The saver only ever writes into the
    // session's own folder, so it is done here, on the control thread,
    // once the saver has written what it was given into the old name.
    const std::filesystem::path target =
        std::filesystem::path(session_files::session_folder_of(job.file)).lexically_normal();
    if (std::filesystem::path(job.file).is_absolute() && folder_->names_on_save(target.string())) {
        if (playback_->record_requested() && session_.folder_change_refusal().empty()) {
            why = "stop recording to name the session; a take is about to start in " +
                  std::filesystem::path(*session_.folder()).filename().string();
            return false;
        }
        const std::string before = *session_.folder();
        fence_saver("Finishing the last save before naming the session");
        std::string caution;
        if (!folder_->rename(session_, target.string(), caution)) {
            why = caution;
            return false;
        }
        playback_->folder_renamed(before, *session_.folder());
        if (!caution.empty()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = caution;
            post_transient(e);
        }
        announce_folder();
    }
    // A copy that shares every state: the saver reads it while edits go on.
    job.document = document_->current();
    job.state_source = *session_.folder();
    const bool take_open = session_.recording_take() != 0;
    saver_->set_take_open(take_open);
    if (take_open) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "Saving after the next checkpoint";
        post_transient(e);
    }
    submitted_revision_ = document_->current().revision;
    saver_->submit(std::move(job));
    ++saves_in_flight_;
    return true;
}

bool EngineControlServer::save_as(ClientId from, const api::ModelRequest& m, std::string& why) {
    SessionSaver::Job job;
    uint32_t flags = 0;
    if (!api::wire::decode_save_as(m.op, job.file, flags, job.bytes, why)) return false;
    job.copy = (flags & api::kSaveAsCopy) != 0;
    job.media = (flags & api::kSaveAsNoAudio) == 0;
    if (!job.media && !job.copy) {
        why = "a session saved as without its audio would point outside its folder; Save Copy In "
              "can leave the audio out";
        return false;
    }
    // A take belongs to the folder it was started in (ADR-0018 §1), and a
    // copy of the folder taken while one is written would hold half of it.
    if (std::string busy = session_.folder_change_refusal(); !busy.empty()) {
        why = "stop recording before saving the session as another: " + busy;
        return false;
    }
    if (playback_->record_requested()) {
        why = "stop recording before saving the session as another: a take is about to start";
        return false;
    }
    if (save_as_in_flight_) {
        why = "a Save As is still being written; wait for it to finish";
        return false;
    }
    if (!std::filesystem::path(job.file).is_absolute()) {
        why = "a session file is an absolute path ending in \".sonora\", not \"" + job.file + "\"";
        return false;
    }
    std::error_code ec;
    const std::filesystem::path source = std::filesystem::absolute(*session_.folder(), ec);
    job.kind = SessionSaver::Kind::SaveAs;
    job.client = from;
    job.seq = m.seq;
    job.document = document_->current();
    job.state_source = (ec ? std::filesystem::path(*session_.folder()) : source).lexically_normal().string();
    api::EngineEvent e;
    e.kind = api::EventKind::Notice;
    e.text = (job.copy ? "Saving a copy in " : "Saving as ") +
             std::filesystem::path(job.file).parent_path().string() +
             (job.media ? ": linking or copying the audio" : "");
    post_transient(e);
    submitted_revision_ = document_->current().revision;
    save_as_in_flight_ = true;
    saver_->submit(std::move(job));
    return true;
}

void EngineControlServer::finish_save_as(const SessionSaver::Done& d) {
    save_as_in_flight_ = false;
    if (!d.ok) {
        reply(d.client, d.seq, DispatchResult::Failed, d.message);
        return;
    }
    std::string message = d.message;
    const auto add = [&message](const std::string& line) {
        message = message.empty() ? line : message + "; " + line;
    };
    if (!d.copy) {
        namespace fs = std::filesystem;
        const std::string target = fs::path(session_files::session_folder_of(d.file)).lexically_normal().string();
        std::string why = session_.folder_change_refusal();
        std::vector<std::string> notices;
        // The fence is unpaced, so only once the folder can be entered
        // (#164 review). Anything still queued writes the folder being
        // left, which is unlocked once the new one is entered (PR #142
        // review N3).
        if (why.empty()) fence_saver("Finishing the last save before moving the session");
        if (why.empty() && folder_->enter(session_, target, ActiveFolder::Kind::Named, why, notices)) {
            for (const std::string& line : notices) {
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = line;
                post_event(e);
            }
            take_ = session_.next_free_take();
            publisher_->set_take(take_);
            session_file_ = d.file;
            covered_revision_ = submitted_revision_;
            next_autosave_ms_ = steady_ms_now() + opts_.autosave_period_ms;
            // The offer names its folder; the new one holds the same takes.
            withdraw_orphans();
            offer_orphans();
        } else {
            add("the copy is written, but the session stays in " + *session_.folder() + ": " + why);
        }
        // Before the reply: the interface takes the new folder from it.
        announce_folder();
    }
    reply(d.client, d.seq, DispatchResult::Ok, message);
}

void EngineControlServer::autosave_when_due() {
    if (opts_.autosave_period_ms == 0 || autosave_in_flight_ || save_as_in_flight_) return;
    const bool untitled = session_file_.empty();
    if (untitled && (!folder_->untitled() || saves_in_flight_ > 0)) return;
    const uint64_t revision = document_->current().revision;
    if (revision == covered_revision_) return;
    const uint64_t now = steady_ms_now();
    if (!autosave_soon_ && now < next_autosave_ms_) return;
    // Only into the folder the session is in: its lock is held.
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path active = fs::absolute(*session_.folder(), ec).lexically_normal();
    if (active.filename().empty()) active = active.parent_path();
    // As if its file were named after the folder: an Untitled folder is
    // renamed only by the first Save, which makes it Named, so the name
    // holds for as long as the session is untitled.
    const std::string file =
        untitled ? (active / (active.filename().string() + ".sonora")).string() : session_file_;
    if (fs::path(session_files::session_folder_of(file)).lexically_normal() != active) return;
    if (untitled) {
        folder_->set_untitled_autosave(fs::path(session_files::autosave_file_of(file)).filename().string());
    }
    SessionSaver::Job job;
    job.kind = SessionSaver::Kind::Autosave;
    job.file = file;
    job.document = document_->current();
    job.state_source = active.string();
    job.adopt = std::move(adopt_autosave_);
    adopt_autosave_.clear();
    autosave_in_flight_ = true;
    autosave_soon_ = false;
    autosave_prior_revision_ = covered_revision_;
    autosave_revision_ = revision;
    covered_revision_ = revision;
    next_autosave_ms_ = now + opts_.autosave_period_ms;
    saver_->submit(std::move(job));
}

void EngineControlServer::drop_untitled_autosave() {
    const std::string name = folder_->untitled_autosave();
    if (name.empty()) return;
    folder_->set_untitled_autosave({});
    // The saver is past it: no untitled autosave is handed over while a Save
    // is in flight, and the ones before the Save were written before it.
    namespace fs = std::filesystem;
    const fs::path file = fs::path(*session_.folder()) / session_files::kBackupsDir / name;
    std::error_code ec;
    if (fs::is_regular_file(fs::symlink_status(file, ec)) && !ec) fs::remove(file, ec);
}

uint64_t EngineControlServer::autosaves() const { return saver_->autosaves(); }

void EngineControlServer::follow_saver() {
    saver_->set_take_open(session_.recording_take() != 0);
    saver_->set_transport_stopped(session_.transport().state() == TransportState::Stopped);
    for (SessionSaver::Done& d : saver_->take_done()) {
        if (d.kind == SessionSaver::Kind::States) {
            finish_flush(d.seq, d.ok, d.message);
            continue;
        }
        if (d.kind == SessionSaver::Kind::SaveAs) {
            finish_save_as(d);
            continue;
        }
        if (d.kind == SessionSaver::Kind::Autosave) {
            autosave_in_flight_ = false;
            // Not covered after all: retried a period later without waiting
            // for another edit, unless a Save has covered another revision.
            if (!d.ok && covered_revision_ == autosave_revision_) covered_revision_ = autosave_prior_revision_;
            // Held: an autosave that keeps failing is protection the
            // operator believes they have. Said once until one succeeds.
            if (!d.ok && !autosave_failed_said_) {
                autosave_failed_said_ = true;
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = "Autosave failed: " + d.message + ". Save the session to keep the edits";
                post_event(e);
            } else if (d.ok) {
                autosave_failed_said_ = false;
            }
            if (d.ok && !d.set_aside.empty()) {
                // Held: the operator must know where the crash's edits are.
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = "The autosave of an earlier run, which may hold edits the file lacks, was kept as " +
                         d.set_aside + " in Session File Backups";
                post_event(e);
            } else if (d.ok && !d.message.empty()) {
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = "Autosaved, but " + d.message;
                post_transient(e);
            }
            continue;
        }
        if (d.kind == SessionSaver::Kind::Save && saves_in_flight_ > 0) --saves_in_flight_;
        if (d.kind == SessionSaver::Kind::Save && d.seq != 0 && d.ok) {
            session_file_ = d.file;
            covered_revision_ = submitted_revision_;
            next_autosave_ms_ = steady_ms_now() + opts_.autosave_period_ms;
            drop_untitled_autosave();
        }
        if (d.seq != 0) {
            reply(d.client, d.seq, d.ok ? DispatchResult::Ok : DispatchResult::Failed, d.message);
        }
        if (!d.notice.empty()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = d.notice;
            post_transient(e);
        }
    }
}

}  // namespace sonora

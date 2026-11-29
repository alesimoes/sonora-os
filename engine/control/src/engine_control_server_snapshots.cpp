// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: the document snapshot, encoded off the control thread and paced out.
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

namespace {

// Two parts in a client's transport at once (ADR-0015 §4, as the large
// message path allows two in flight), so its socket buffer never holds the
// whole table and a slow reader is not dropped for not reading.
constexpr std::size_t kPacedBytes = 2 * api::wire::kMaxPartBytes;

std::vector<EngineControlServer::Frame> frames_of(const api::ModelUpdate& m) {
    std::string bytes, error;
    api::wire::encode(m, bytes);
    std::vector<std::string> frames;
    // Cannot fail: a part is at most kMaxPartBytes, the window is trimmed to
    // kMaxModelBytes, both under kMaxMessageBytes.
    api::wire::split_frames(bytes, frames, error);
    std::vector<EngineControlServer::Frame> out;
    out.reserve(frames.size());
    for (std::string& f : frames) out.push_back(std::make_shared<const std::string>(std::move(f)));
    return out;
}

}  // namespace

void EngineControlServer::encode(SnapshotJob& job) {
    model::ReplicationUpdate u;
    job.ok = model::encode_snapshot(std::move(*job.history), u, job.error,
                                    api::wire::kMaxModelBytes);
    job.history.reset();
    if (job.ok) {
        job.floor = u.undo_floor;
        api::ModelUpdate header = to_wire(u);
        header.kind = api::ModelUpdateKind::SnapshotHeader;
        header.bytes.clear();
        header.part_count = u.parts.size();
        for (const std::string& p : u.parts) header.part_bytes += p.size();
        job.messages.reserve(u.parts.size() + 2);
        if (!u.parts.empty()) job.messages.push_back(frames_of(header));
        for (std::string& p : u.parts) {
            api::ModelUpdate part;
            part.kind = api::ModelUpdateKind::SnapshotPart;
            part.revision = u.revision;
            part.undo_floor = u.undo_floor;
            part.bytes = std::move(p);
            job.messages.push_back(frames_of(part));
            // Its frames hold it now.
            std::string().swap(part.bytes);
        }
        u.parts.clear();
        job.messages.push_back(frames_of(to_wire(u)));
    }
    snapshots_encoded_.fetch_add(1, std::memory_order_acq_rel);
    job.done.store(true, std::memory_order_release);
}

void EngineControlServer::encode_loop() {
    for (;;) {
        std::shared_ptr<SnapshotJob> job;
        {
            std::unique_lock<std::mutex> lock(jobs_mutex_);
            jobs_wake_.wait(lock, [this]() { return jobs_stop_ || !jobs_.empty(); });
            if (jobs_stop_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        encode(*job);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_ready_ = true;
        }
        wake_.notify();
    }
}

std::shared_ptr<EngineControlServer::SnapshotJob> EngineControlServer::snapshot_job() {
    std::shared_ptr<SnapshotJob> last = last_job_.lock();
    if (last && last->holders > 0 && last->generation == session_generation_ &&
        last->revision == document_->current().revision) {
        return last;
    }
    auto job = std::make_shared<SnapshotJob>();
    const auto t0 = std::chrono::steady_clock::now();
    job->history = std::make_unique<model::History>(document_->history());
    const auto us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                              std::chrono::steady_clock::now() - t0)
                                              .count());
    if (us > longest_copy_us_.load(std::memory_order_relaxed)) {
        longest_copy_us_.store(us, std::memory_order_release);
    }
    job->generation = session_generation_;
    job->revision = document_->current().revision;
    last_job_ = job;
    if (encoder_.joinable()) {
        {
            std::lock_guard<std::mutex> lock(jobs_mutex_);
            jobs_.push_back(job);
        }
        jobs_wake_.notify_one();
    } else {
        // Before the threads start (start(out)) nothing edits the document,
        // and the first client's Snapshot must be out when start() returns.
        encode(*job);
    }
    return job;
}

void EngineControlServer::send_snapshot(const std::vector<ClientId>& to, uint64_t reply_seq) {
    std::shared_ptr<SnapshotJob> job;
    for (const ClientId id : to) {
        const auto it = clients_.find(id);
        if (it == clients_.end()) continue;
        Client& c = it->second;
        // One this client has not begun, of this session: the updates held
        // behind it bring the replica from it to now.
        std::shared_ptr<SnapshotJob> answer;
        for (std::size_t i = 0; i < c.held.size(); ++i) {
            const Held& h = c.held[i];
            if (h.job && h.reply_to == 0 && !(i == 0 && c.job_sent > 0) &&
                h.job->generation == session_generation_) {
                answer = h.job;
            }
        }
        if (!answer) {
            if (!job) job = snapshot_job();
            answer = job;
            Held h;
            h.job = job;
            ++job->holders;
            c.held.push_back(std::move(h));
        }
        if (reply_seq != 0 && id == to.front()) {
            Held r;
            r.job = answer;
            r.reply_to = reply_seq;
            c.held.push_back(std::move(r));
        }
        snapshots_asked_.fetch_add(1, std::memory_order_acq_rel);
    }
    pump_snapshots();
}

void EngineControlServer::drop_overflowed() {
    if (!overflowed_) return;
    overflowed_ = false;
    std::vector<ClientId> ids;
    for (auto& [id, c] : clients_) {
        if (!c.overflowed) continue;
        // In process there is no transport to close; what it was not sent
        // is lost, as refuse() says, and it carries on.
        if (!c.refuse) {
            c.overflowed = false;
            continue;
        }
        ids.push_back(id);
    }
    for (const ClientId id : ids) {
        refuse(id, "the interface stopped reading while its Snapshot was sent: more than " +
                       std::to_string(opts_.max_held_bytes) + " bytes waited behind it");
    }
}

bool EngineControlServer::pump_snapshots() {
    bool sending = false;
    for (auto& [id, c] : clients_) {
        while (!c.held.empty()) {
            Held& h = c.held.front();
            if (h.job && !h.job->done.load(std::memory_order_acquire)) break;
            if (h.job && h.reply_to != 0) {
                const SnapshotJob& j = *h.job;
                api::CommandReply r;
                r.seq = h.reply_to;
                r.result = j.ok ? DispatchResult::Ok : DispatchResult::Failed;
                r.message = j.ok ? "" : j.error;
                std::string bytes;
                api::wire::encode(r, bytes);
                write_to(c, bytes);
            } else if (h.job) {
                SnapshotJob& j = *h.job;
                if (j.ok && !j.floor_followed && j.generation == session_generation_) {
                    // What the copy evicted to fit; the other replicas follow
                    // the floor with the next update.
                    document_->follow_floor(j.floor);
                    j.floor_followed = true;
                }
                if (!j.ok && c.job_sent == 0) {
                    api::EngineEvent e;
                    e.kind = api::EventKind::Notice;
                    e.text = "the engine could not send its document: " + j.error;
                    std::string bytes;
                    api::wire::encode(e, bytes);
                    write_to(c, bytes);
                }
                bool room = true;
                while (j.ok && c.job_sent < j.messages.size()) {
                    if (c.queued && c.job_sent > 0) {
                        std::size_t size = 0;
                        for (const Frame& f : j.messages[c.job_sent]) size += f->size();
                        const std::size_t q = c.queued();
                        if (q > 0 && q + size > kPacedBytes) {
                            room = false;
                            break;
                        }
                    }
                    write_frames(c, j.messages[c.job_sent++]);
                }
                if (!room) {
                    sending = true;
                    break;
                }
                c.job_sent = 0;
                --j.holders;
            } else if (!h.frames.empty()) {
                for (const Frame& f : h.frames) c.held_bytes -= f->size();
                write_frames(c, h.frames);
            } else {
                c.held_bytes -= h.bytes.size();
                write_to(c, h.bytes);
            }
            c.held.pop_front();
        }
    }
    sending_snapshot_ = sending;
    return sending;
}

}  // namespace sonora

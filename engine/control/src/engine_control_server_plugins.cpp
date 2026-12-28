// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: the plug-in hosts, their catalog, their state flushes and
// their telemetry.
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

void EngineControlServer::start_hosting() {
    if (hosting_tried_ || !scanner_) return;
    const uint32_t frames = audio_ != nullptr ? audio_->buffer_frames() : opts_.plugin_block_frames;
    if (frames == 0) return;
    hosting_tried_ = true;
    PluginHostingConfig hc;
    hc.host_path = opts_.plugin_host;
    hc.bundles = opts_.plugin_bundles;
    hc.sample_rate = session_.config().sample_rate;
    hc.block_frames = frames;
    hc.max_block_frames = session_.config().playback.max_block_frames;
    hc.max_stores = session_.config().playback.max_param_stores;
    hosting_ = std::make_unique<PluginHosting>(session_, hc, *scanner_);
    editors_ = std::make_unique<PluginEditors>(*hosting_);
    if (!hosting_->ok()) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = hosting_->why();
        post_event(e);
    }
    publisher_->set_health(api::kHealthPluginsDisabled, !hosting_->ok());
    playback_->set_chain_resolver([this](const model::TrackEdit& t, uint32_t engine_track, ChainBinding& b) {
        hosting_->resolve(t, engine_track, b);
    });
    playback_->set_tail_resolver(
        [this](model::Id strip, ChainBinding& b) { return hosting_->resolve_tail(strip, b); });
    playback_->set_lane_resolver(
        [this](const model::TrackEdit& t, model::Id insert, const std::string& key, LaneTarget& target) {
            return hosting_->resolve_lane(t, insert, key, target);
        });
    hosting_->show(document_->current(), true);
    open_deadline_ms_ = steady_ms_now() + opts_.plugin_open_wait_ms;
    show_document(false);
    show_inserts(false);
}

bool EngineControlServer::plugins_loading() const {
    return hosting_ && hosting_->loading() > 0 && steady_ms_now() < open_deadline_ms_;
}

void EngineControlServer::release_plays(bool cancelled) {
    std::vector<HeldPlay> held;
    held.swap(held_plays_);
    bool played = false;
    for (HeldPlay& p : held) {
        if (cancelled) {
            reply(p.to, p.seq, DispatchResult::Failed, "cancelled");
            continue;
        }
        // One roll for every press that waited.
        std::string why;
        const DispatchResult d = played ? DispatchResult::Ok : registry_.dispatch(p.command, p.ctx, why);
        played = played || d == DispatchResult::Ok;
        reply(p.to, p.seq, d, why);
    }
}

void EngineControlServer::post_editor_events() {
    if (!editors_) return;
    for (const api::EngineEvent& e : editors_->take_events()) post_transient(e);
}

void EngineControlServer::release_editors(const std::string& why) {
    if (!editors_) return;
    editors_->close_all(why);
    post_editor_events();
    editors_.reset();
}

void EngineControlServer::apply_hosting_ops(std::vector<model::Operation>& ops) {
    for (const model::Operation& op : ops) {
        model::ReplicationUpdate u;
        std::string why;
        if (document_->apply(op, u, why)) {
            send_update(u);
        } else {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = "a value moved in a plugin's editor could not be recorded: " + why;
            post_event(e);
        }
    }
}

void EngineControlServer::show_inserts(bool new_session) {
    const auto say = [this](uint64_t insert, const std::string& text) {
        if (text.empty()) fault_text_.erase(insert);
        else fault_text_[insert] = text;
        api::EngineEvent e;
        e.kind = api::EventKind::PluginFault;
        e.insert = insert;
        e.text = text;
        post_event(e);
    };
    if (new_session) {
        // Copied: post_event() erases from the map as each is cleared.
        std::vector<uint64_t> standing;
        for (const auto& [insert, bytes] : plugin_faults_) standing.push_back(insert);
        for (const uint64_t insert : standing) say(insert, "");
        late_plugins_.forget();
    }

    const model::Snapshot& doc = document_->current();
    const auto& tracks = doc.edit->tracks;
    static const std::vector<model::Insert> kNoInserts;
    std::set<uint64_t> in_chain;
    for (std::size_t t = 0; t < session_.tracks().size(); ++t) {
        uint32_t flags[api::kInsertSlots] = {};
        const auto& inserts = t < tracks.size() ? tracks[t]->inserts : kNoInserts;
        for (const model::Insert& in : inserts) {
            const model::InsertMix* m = doc.mix.find_insert(in.id);
            // Without hosting every insert shows faulted (§5.5); with it, an
            // active one shows what its host says, an inactive one nothing.
            uint32_t hosted = 0;
            if (!hosting_) hosted = api::kInsertFaulted;
            else if (in.active) hosted = hosting_->insert_flags(in.id);
            flags[in.slot] = api::kInsertPresent | hosted | (in.active ? api::kInsertActive : 0u) |
                             (m != nullptr && m->bypass ? api::kInsertBypassed : 0u);
            if (!in.active) continue;
            // One fault stands per insert, the latest replacing the last
            // (ADR-0012 §8); from the hosts when there are any.
            std::string text;
            if (!hosting_) {
                text = in.plugin.name + " (" + tracks[t]->name + ", slot " +
                       std::string(1, static_cast<char>('A' + in.slot)) + ") is not running: " + kNoHosting;
            } else if (auto f = hosting_->faults().find(in.id); f != hosting_->faults().end()) {
                text = f->second;
            }
            if (text.empty()) continue;
            in_chain.insert(in.id);
            if (auto shown = fault_text_.find(in.id); shown != fault_text_.end() && shown->second == text) continue;
            say(in.id, text);
        }
        for (uint32_t k = 0; k < api::kInsertSlots; ++k) {
            publisher_->set_insert_flags(static_cast<uint32_t>(t), k, flags[k]);
        }
    }
    gather_plugin_counts_into(plugin_counts_, hosting_.get(), doc, session_.tracks().size());
    publish_plugin_counts(plugin_counts_, *publisher_);
    publish_strip_inserts(doc, kNoHosting, in_chain, say);
    std::vector<uint64_t> gone;
    for (const auto& [insert, bytes] : plugin_faults_) {
        if (in_chain.count(insert) == 0) gone.push_back(insert);
    }
    for (const uint64_t insert : gone) say(insert, "");
}

bool EngineControlServer::flush_plugin_state(ClientId from, const api::ModelRequest& m, std::string& why) {
    const std::string& which = m.op;
    uint64_t id = 0;
    if (!which.empty()) {
        for (const char c : which) {
            if (c < '0' || c > '9' || id > (UINT64_MAX - 9) / 10) {
                why = "\"" + which + "\" is not an insert id";
                return false;
            }
            id = id * 10 + static_cast<uint64_t>(c - '0');
        }
        model::StripInsertAt at;
        if (!model::find_strip_insert(*document_->current().edit, id, at)) {
            why = "insert " + which + " is not on any track, aux bus or the Master";
            return false;
        }
    }
    if (!hosting_) {
        // Nothing runs: every insert's last state is the one the document
        // already holds, so there is nothing to record.
        reply(from, m.seq, DispatchResult::Ok, "");
        return true;
    }
    PendingFlush f;
    f.to = from;
    f.seq = m.seq;
    f.generation = session_generation_;
    // A take open or closing: the hosts copy and hash no plugin file
    // (ADR-0029 §6), and a state whose file still needs a copy fails.
    f.reading = hosting_->request_states(id, document_->current(), takes_in_flight());
    flushes_[next_flush_++] = std::move(f);
    // Nothing to wait for (no running instance) is answered now.
    follow_flushes();
    return true;
}

void EngineControlServer::drop_reading_flushes() {
    // The server has stopped (after_deactivate), so no reply would leave;
    // what matters is that the next activation's flush ids, which start
    // again at 1, never find these.
    for (auto it = flushes_.begin(); it != flushes_.end();)
        it = it->second.reading != 0 ? flushes_.erase(it) : std::next(it);
}

void EngineControlServer::follow_flushes() {
    if (!hosting_) return;
    for (PluginHosting::Flush& done : hosting_->take_flushes()) {
        const auto it = std::find_if(flushes_.begin(), flushes_.end(),
                                     [&](const auto& p) { return p.second.reading == done.id; });
        if (it == flushes_.end()) continue;
        it->second.reading = 0;
        it->second.flush = std::move(done);
        // Read for a session since closed: its states are not this one's,
        // and the folder they were for may be another engine's by now.
        if (it->second.generation != session_generation_) {
            finish_flush(it->first, false, "");
            continue;
        }
        // The hosts saved the states' files into the folder the session had
        // when they were asked: one it has left since (Save As) does not
        // hold them, and the document must not name them.
        const std::string folder = *session_.folder();
        std::error_code ec;
        const std::string here = std::filesystem::absolute(folder, ec).lexically_normal().string();
        bool files = false;
        for (const PluginHosting::StateRead& s : it->second.flush.states) files = files || !s.files.empty();
        if (files && here != it->second.flush.save_dir) {
            finish_flush(it->first, false, "the session's folder changed while they were read; save again");
            continue;
        }
        SessionSaver::Job job;
        job.kind = SessionSaver::Kind::States;
        job.seq = it->first;
        job.file = folder;
        for (const PluginHosting::StateRead& s : it->second.flush.states) {
            if (!s.sha256.empty()) job.states.push_back({s.sha256, s.bytes});
            for (const model::PluginFileRef& f : s.files) job.plugin_files[f.path] = f;
        }
        if (job.states.empty()) {
            finish_flush(it->first, true, "");
            continue;
        }
        // Paced behind the disk thread's checkpoints, as a save is: a flush
        // during a take must not push the take's own syncs into an overrun.
        saver_->set_take_open(session_.recording_take() != 0);
        saver_->submit(std::move(job));
    }
}

void EngineControlServer::finish_flush(uint64_t id, bool written, const std::string& why) {
    const auto it = flushes_.find(id);
    if (it == flushes_.end()) return;
    PendingFlush f = std::move(it->second);
    flushes_.erase(it);
    std::vector<std::string> failed = f.flush.failed;
    if (f.generation != session_generation_) {
        if (f.for_render) return;   // the open has ended the render already
        reply(f.to, f.seq, DispatchResult::Failed,
              "a session was opened while the plug-ins' states were being saved; nothing was recorded");
        return;
    }
    if (!written) {
        failed.insert(failed.begin(), "the plug-ins' states could not be written: " + why);
    } else if (hosting_) {
        // The files are on the medium: now the document may name them.
        std::vector<model::Operation> ops = hosting_->states_saved(f.flush, document_->current());
        for (const model::Operation& op : ops) {
            model::ReplicationUpdate u;
            std::string refused;
            if (document_->apply(op, u, refused)) send_update(u);
            else failed.push_back("a plug-in state could not be recorded: " + refused);
        }
        if (!ops.empty()) {
            hosting_->show(document_->current(), false);
            show_inserts(false);
        }
    } else {
        failed.insert(failed.begin(), "plug-in hosting stopped before the plug-ins' states were recorded");
    }
    std::string message;
    for (const std::string& line : failed) message += (message.empty() ? "" : "; ") + line;
    if (f.for_render) {
        render_states_saved(message);
        return;
    }
    if (f.file_insert != 0) {
        // plugin.file.set: the plug-in holds the file either way; what failed
        // is its copy into the session, which the next save tries again.
        api::InsertInfo info;
        std::string why;
        if (failed.empty() && plugin_insert_info(f.file_insert, info, why)) message = api::encode_insert_info(info);
        else if (failed.empty()) failed.push_back(why);
        if (!failed.empty()) {
            message.clear();
            for (const std::string& line : failed) message += (message.empty() ? "" : "; ") + line;
            message = "the plug-in loaded the file, but it is not saved with the session yet: " + message;
        }
    }
    reply(f.to, f.seq, failed.empty() ? DispatchResult::Ok : DispatchResult::Failed, message);
}

void EngineControlServer::send_catalog(Client& client) {
    std::string bytes, why;
    if (!scanner_) {
        // No host: nothing can be offered (kNoHosting).
        api::PluginCatalog empty;
        empty.generation = 1;
        if (api::wire::encode(empty, bytes, why)) send_to(client, bytes);
        return;
    }
    // Generation 0 and empty until the worker has read its cache. Encoded
    // and split by the worker, never here (rt-engineer 2 on #95), and the
    // same frames go to every client.
    const auto& c = scanner_->catalog();
    if (c->api_frames) send_frames(client, *c->api_frames);
    else if (api::wire::encode(c->api, bytes, why)) send_to(client, bytes);
}

void EngineControlServer::follow_scanner() {
    if (!scanner_) return;
    // Change D: no catalog probe starts while the transport records, or is
    // about to.
    const bool recording =
        session_.transport().state() == TransportState::Recording || playback_->record_requested();
    scanner_->exchange(recording);
    for (const std::string& text : scanner_->take_notices()) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = text;
        post_event(e);
    }
    const auto& c = scanner_->catalog();
    if (c->generation != 0 && c->generation != catalog_sent_) {
        // Item 5: again whenever a scan completes with a different result.
        catalog_sent_ = c->generation;
        if (c->api_frames)
            for (auto& [id, client] : clients_) send_frames(client, *c->api_frames);
    }
}

void EngineControlServer::forward_telemetry() {
    if (!hosting_ || !scanner_ || clients_.empty()) return;
    telemetry_reads_.clear();
    hosting_->read_telemetry(telemetry_reads_);
    const uint64_t now = steady_ns();
    const auto catalog = scanner_->catalog();
    std::set<uint64_t> live;
    for (const PluginHosting::TelemetryRead& r : telemetry_reads_) {
        live.insert(r.insert);
        const api::PluginInfo* info = catalog_find(*catalog, r.plugin.format, r.plugin.id);
        api::PluginTelemetry frame;
        if (info == nullptr || !telemetry_frame(*info, r.insert, r.snapshot, frame)) continue;
        const bool watched = plugin_graphs_.watched(r.insert);
        if (info->meters.empty() && curve_repeat_.due(r.insert, now)) telemetry_throttle_.forget(r.insert);
        if (!telemetry_throttle_.admit(r.insert, PluginGraphs::progress(r.snapshot.sequence, r.block, watched),
                                       now))
            continue;
        const bool gr0 = !info->meters.empty() &&
                         info->meters[0].kind == static_cast<uint32_t>(api::PluginMeterKind::GainReduction);
        plugin_graphs_.fill(r.insert, r.block, gr0, session_.config().sample_rate, now, frame);
        std::string bytes, why;
        if (api::wire::encode(frame, bytes, why)) send(bytes);
    }
    // An insert that is gone starts afresh if its id ever comes back.
    for (const uint64_t id : telemetry_live_)
        if (live.count(id) == 0) {
            telemetry_throttle_.forget(id);
            curve_repeat_.forget(id);
        }
    plugin_graphs_.forget_except(live);
    telemetry_live_ = std::move(live);
}

}  // namespace sonora

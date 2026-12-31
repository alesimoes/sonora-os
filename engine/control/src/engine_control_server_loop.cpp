// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: its threads, the control loop and its turn.
#include "sonora/engine_control_server.h"
#include "sonora/unused_media_service.h"
#include "sonora/monitor_tap_follower.h"
#include "sonora/balance_commands.h"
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

// How long the control thread sleeps when nothing arrives: the period of
// the take-failure and fatal checks, as the terminal loop's frame was.
constexpr auto kIdle = std::chrono::milliseconds(50);

// While the controller waits for a plan, a locate, a roll or a take. The
// reader's window ends the sleep itself (DiskReader::on_progress); this is
// the bound for what only the audio thread moves and may not signal (a
// locate applied, a block begun that frees a retired plan).
constexpr auto kBusy = std::chrono::milliseconds(2);

}  // namespace

EngineControlServer::~EngineControlServer() {
    stop();
    // The backend is deactivated before the server goes (engine/app), so no
    // callback still holds the voice.
    session_.set_loop_preview(nullptr);
    // A render reads the hosts and rolls the playback controller: it goes first.
    render_.reset();
    // Its worker only reads files; the copy of one unplaced is removed.
    elastic_.reset();
    // The editor service is the hosting's link: it goes before it.
    editors_.reset();
    // Hosts before the plans that name their slots are freed.
    hosting_.reset();
    // Every probe child killed and reaped before its thread is joined.
    scanner_.reset();
    preset_reader_.reset();
    // Its destructor waits for the reader to let go of the plans this side
    // still owns, so it goes while the session's reader is certainly there.
    playback_.reset();
}

void EngineControlServer::after_deactivate() {
    if (running()) return;
    // One backend activation (amendment item 4): no callback runs now, so
    // the runner, the hosts and their regions may go.
    playback_->set_chain_resolver(ChainResolver());
    playback_->set_lane_resolver(LaneResolver());
    playback_->set_tail_resolver(TailResolver());
    drop_reading_flushes();
    // Their hosts go now; as for the flushes above, no reply would leave.
    file_sets_.clear();
    // Its worker reads the hosts that go next.
    render_.reset();
    render_waiting_.reset();
    release_editors("the plug-in hosts were stopped with the audio device");
    hosting_.reset();
    // The next activation builds hosting again, for its own period.
    hosting_tried_ = false;
    playback_->after_deactivate();
}

void EngineControlServer::start_threads() {
    // Something on the block before anyone reads it, so the first look at
    // the heartbeat is not "never published".
    publisher_->publish_once();
    publisher_->start();
    // The publish gate, a locate and a roll wait on the reader's window:
    // its pass ends the control thread's sleep, where a 2 ms look did.
    session_.reader().on_progress([this] { wake_.notify(); });
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
    }
    next_housekeeping_ns_ = 0;
    running_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(jobs_mutex_);
        jobs_stop_ = false;
    }
    encoder_ = std::thread([this]() { encode_loop(); });
    saver_->start();
    thread_ = std::thread([this]() { run(); });
}

void EngineControlServer::start() {
    if (running()) return;
    start_threads();
}

void EngineControlServer::start(Outbound out) {
    if (running()) return;
    Client& c = clients_[kFirstClient];
    c.out = std::move(out);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        backlog_[kFirstClient] = 0;
    }
    client_count_.store(clients_.size(), std::memory_order_release);
    greet(kFirstClient);
    start_threads();
}

void EngineControlServer::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        inbound_.clear();
        backlog_.clear();
    }
    wake_.notify();
    room_.notify_all();
    if (thread_.joinable()) thread_.join();
    // As the clients that asked for it go: a server started again begins off.
    if (balance_) balance_->disable();
    session_.reader().on_progress({});
    {
        std::lock_guard<std::mutex> lock(jobs_mutex_);
        jobs_stop_ = true;
        jobs_.clear();
    }
    jobs_wake_.notify_all();
    if (encoder_.joinable()) encoder_.join();
    // The control thread is joined: its edits go to the autosave last.
    final_autosave();
    // A save already handed over is finished, never dropped half-way; its
    // reply has nobody to go to.
    saver_->stop();
    saver_->take_done();
    publisher_->stop();
    running_.store(false, std::memory_order_release);
    // No pump will open the gate now. Withdrawn, so a server started again
    // does not start a take nobody is waiting for.
    playback_->cancel_record();
    for (const HeldReply& h : held_records_) {
        reply(h.to, h.seq, DispatchResult::Failed, "cancelled");
    }
    held_records_.clear();
    clients_.clear();
    client_count_.store(0, std::memory_order_release);
}

void EngineControlServer::apply_mix() {
    playback_->apply_mix(document_->current());
    riders_.clear();
    send_riders_.clear();
}

void EngineControlServer::run() {
    std::deque<Inbound> batch;
    std::vector<std::deque<Inbound>> lanes;
    std::map<ClientId, std::size_t> lane_of;
    std::vector<platform::WaitSet::Watch> watches;
    for (;;) {
        // Clients' frames, a Snapshot or a save result (set under mutex_,
        // then notify()), or a plug-in host that exited or whose socket can
        // take the next frames of a Load (M3 on #78): whichever comes first
        // ends the sleep. A notify() between the look and the sleep is kept
        // by the WaitSet, so that sleep ends at once.
        bool work = false;
        int period_ms = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            work = snapshot_ready_ || save_ready_ || !inbound_.empty();
            const bool bridging = hosting_ && hosting_->bridging();
            period_ms = int((playback_busy() || sending_snapshot_ || bridging ? kBusy : kIdle).count());
            // A chase decodes and acts every LtcSyncControl::kTickMs.
            if (ltc_ && ltc_->active()) {
                period_ms = std::min(period_ms, int(LtcSyncControl::kTickMs));
            }
        }
        if (!work) {
            if (hosting_) hosting_->watch(watches);
            else watches.clear();
            wake_.wait(watches.data(), watches.size(), period_ms);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            snapshot_ready_ = false;
            save_ready_ = false;
            batch.swap(inbound_);
        }
        // One item per client in turn: a client with much queued cannot
        // hold another's request behind all of it. Each client's own order
        // is kept.
        lanes.clear();
        lane_of.clear();
        for (Inbound& in : batch) {
            const auto [it, fresh] = lane_of.emplace(in.client, lanes.size());
            if (fresh) lanes.emplace_back();
            lanes[it->second].push_back(std::move(in));
        }
        batch.clear();
        for (bool more = true; more;) {
            more = false;
            for (std::deque<Inbound>& lane : lanes) {
                if (lane.empty()) continue;
                take(lane.front());
                lane.pop_front();
                more = more || !lane.empty();
            }
        }
        unpark();
        release_handled();
        pump_snapshots();
        tick();
        drop_overflowed();
    }
}

void EngineControlServer::tick() {
    pump_playback();
    follow_saver();
    follow_bounce();
    {
        const auto folder = session_.folder();
        follow_stems(stems_job_, folder ? *folder : std::string(),
                     [this](api::BounceState state, uint32_t permille, uint64_t files,
                            const std::string& text) {
                         announce_bounce(state, permille, files, text);
                     });
    }
    follow_consolidate();
    follow_render();
    if (elastic_) elastic_->follow();
    autosave_when_due();
    follow_latency();
    follow_reported_latency();
    if (ltc_) ltc_->follow(steady_ms_now());
    if (agent_) agent_->follow();
    if (device_set_) device_set_->follow(steady_ms_now());
    if (loop_preview_) {
        loop_preview_->follow([this](const api::EngineEvent& e) { post_transient(e); });
    }

    // The scan worker's catalog and notices (one try_lock), before the
    // chains read its answers.
    follow_scanner();

    // The plugin side: built once the backend's period is known, then
    // polled every turn (probes, hosts, retiring by epoch). Never waits.
    start_hosting();
    if (hosting_) {
        hosting_->hold_reconfigure(takes_in_flight() || render_ != nullptr || bounce_job_.active());
        hosting_->set_printing(bounce_job_.active() && bounce_job_.real_time());
        PluginHosting::PollResult r =
            hosting_->poll(steady_ms_now(), document_->current(), playback_->oldest_live_epoch());
        // A value moved in a plug-in's own window is in no plan
        // (revision_kind.h): only something that is asks for a build.
        bool replan = r.replan;
        if (!r.ops.empty()) {
            for (const model::Operation& op : r.ops) replan = replan || !keeps_plan(op);
            apply_hosting_ops(r.ops);
            hosting_->show(document_->current(), false);
        }
        if (replan) show_document(false);
        // Not standing (ADR-0012 change G): the count stays in the state
        // block for whoever attaches later.
        for (std::string& text : hosting_->take_notices()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = std::move(text);
            post_transient(e);
        }
        // Held: a file a plug-in keeps may be missing from the session, which
        // the operator must know whenever they look (ADR-0029 §6). Not in
        // notices_, which is never cleared and capped: hosting keeps them by
        // insert for this session, and a client attaching later is sent
        // those (attach()), so restarts never crowd it and a session opened
        // since replays none of the last one's.
        for (std::string& text : hosting_->take_held_notices()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = std::move(text);
            post_transient(e);
        }
        show_inserts(false);
        follow_late_plugins();
        forward_telemetry();
        post_editor_events();
    }
    follow_file_sets();
    follow_flushes();
    follow_balance();
    // Every plug-in of the session just opened has loaded or failed, or the
    // bound has passed: the play that waited goes now.
    if (!held_plays_.empty() && !plugins_loading()) release_plays(false);

    follow_audio_loss();
    if (opts_.activity != nullptr) {
        opts_.activity->tick(session_.folder().get(), hosting_ ? hosting_->loading() : 0,
                             static_cast<uint64_t>(
                                 std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count()));
    }

    // Writing stops at a full disk or the 4 GB limit while the transport
    // still says REC, so the failure is shown the moment the disk thread
    // records it, and until a later take records cleanly.
    if (session_.transport().state() == TransportState::Recording) {
        const std::string failure = session_.take_failure();
        if (!failure.empty() && failed_take_ != take_) {
            failed_take_ = take_;
            take_failed_shown_ = true;
            publisher_->set_health(api::kHealthTakeFailed, true);
            api::EngineEvent e;
            e.kind = api::EventKind::TakeFailed;
            e.frame = static_cast<uint64_t>(take_);
            e.text = "take " + std::to_string(take_) + " failed: " + failure +
                     ". Nothing more is being written; stop the take";
            post_event(e);
        } else if (failure.empty() && take_ != failed_take_ && take_failed_shown_) {
            take_failed_shown_ = false;
            publisher_->set_health(api::kHealthTakeFailed, false);
            api::EngineEvent e;
            e.kind = api::EventKind::TakeFailed;
            e.frame = static_cast<uint64_t>(take_);
            post_event(e);
        }
    }

    if (opts_.housekeeping || opts_.devices != nullptr) {
        const uint64_t now = steady_ns();
        if (now >= next_housekeeping_ns_) {
            next_housekeeping_ns_ = now + opts_.housekeeping_period_ns;
            if (opts_.housekeeping) opts_.housekeeping(*this);
            follow_audio_device();
            follow_audio_output();
        }
    }
}

}  // namespace sonora

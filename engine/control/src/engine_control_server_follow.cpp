// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: what each turn follows: the transport, automation passes, takes,
// playback and latency.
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

// While nothing gave L, how often the server's own figure is read again.
constexpr uint64_t kReportedLatencyPeriodMs = 500;

}  // namespace

void EngineControlServer::follow_transport() {
    // Closed means every file of the take is, with its length final
    // (timeline-model.md: "take closed, length N" before RecordTake).
    for (const Session::ClosedTake& take : session_.closed_takes()) {
        const TakeAdded added = add_closed_take(*document_, session_, take);
        for (const auto& u : added.updates) send_update(u);
        // The autosave that follows every RecordTake (ADR-0015 §6), paced
        // behind a checkpoint if another take is still being written.
        if (!added.updates.empty()) autosave_soon_ = true;
        std::vector<std::string> notices = added.track_notices;
        if (!added.cut_short.empty()) notices.push_back(added.cut_short);
        notices.insert(notices.end(), added.fade_notices.begin(), added.fade_notices.end());
        // A refused take is also a Notice, which stays for the session: the
        // alert below clears on the next clean take, which while rolling can
        // be the next tick, and this take is still not on the timeline then.
        if (!added.refused.empty()) notices.push_back(added.refused);
        for (const std::string& notice : notices) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = notice;
            post_event(e);
        }
        if (!added.refused.empty()) {
            // An error, not a side line: shown as a failed take, until a
            // later take records cleanly, as a take that stopped writing is.
            failed_take_ = take.take;
            take_failed_shown_ = true;
            publisher_->set_health(api::kHealthTakeFailed, true);
            api::EngineEvent e;
            e.kind = api::EventKind::TakeFailed;
            e.frame = static_cast<uint64_t>(take.take);
            e.text = added.refused;
            post_event(e);
        }
        if (!added.updates.empty()) show_document(false);
    }
    playback_->follow_take_end(document_->current());
}

void EngineControlServer::follow_automation() {
    if (pass_drain_.empty()) pass_drain_.resize(1024);
    // Read before the drain: a pass counted as ended then has every write
    // it holds in the ring already.
    const uint64_t ended = session_.automation_passes_ended();
    for (;;) {
        const std::size_t n = session_.take_automation_writes(pass_drain_.data(), pass_drain_.size());
        if (n == 0) break;
        // The document's track ids, sorted, taken once per document: a
        // write per engine track interleaves the tracks, so a one-entry
        // cache missed on almost every write (#267 review). A finished pass
        // can replace the document, so they are taken again after one.
        bool ids_current = false;
        for (std::size_t i = 0; i < n; ++i) {
            const AutomationWrite& w = pass_drain_[i];
            if (w.epoch <= dropped_epoch_) continue;
            if (w.pass != pass_open_) {
                if (pass_open_ != 0) finish_pass();
                ids_current = false;
                pass_open_ = w.pass;
                pass_writes_.clear();
                // A minute of 256-frame blocks on one lane: what most passes
                // hold without the vector growing.
                pass_writes_.reserve(16384);
            }
            // By the track the write's own plan played on its row: the
            // document read here may already hold a reorder or a removal
            // that plan had not caught up with (#262 review N1).
            // An aux return's or the Master's ride (ADR-0027 §10), by its
            // strip key; the Master's is 0, which no track's is.
            if ((w.param & kWriteStripFlag) != 0) {
                PassWrite p;
                if (strip_pass_write(w, document_->current(), p)) {
                    pass_writes_.add(p);
                } else {
                    orphan_writes_.fetch_add(1, std::memory_order_relaxed);
                }
                continue;
            }
            if (w.track_id == 0) continue;
            if (!ids_current) {
                drain_track_ids_.clear();
                for (const auto& t : document_->current().edit->tracks) {
                    drain_track_ids_.push_back(t->id);
                }
                std::sort(drain_track_ids_.begin(), drain_track_ids_.end());
                ids_current = true;
            }
            if (!std::binary_search(drain_track_ids_.begin(), drain_track_ids_.end(), w.track_id)) {
                orphan_writes_.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            PassWrite p;
            if (live_pass_write(w, w.track_id, p)) pass_writes_.add(p);
        }
    }
    if (pass_open_ != 0 && ended >= pass_open_) {
        finish_pass();
        pass_open_ = 0;
    }
    const uint64_t overruns = session_.automation_write_overruns();
    if (overruns != write_overruns_said_) {
        write_overruns_said_ = overruns;
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "automation: the engine dropped " + std::to_string(overruns) +
                 " live automation writes; a written pass may have gaps";
        post_event(e);
    }
}

void EngineControlServer::finish_pass() {
    std::vector<DroppedLane> dropped;
    std::vector<model::EditAutomation> edits = automation_pass_edits(
        document_->current(), pass_writes_.writes(), session_.touch_return_frames(), &dropped);
    // Held, not the status line: that lane's ride is gone, the rest of the
    // pass is kept.
    for (const DroppedLane& d : dropped) {
        std::string name = "a track";
        for (const auto& t : document_->current().edit->tracks) {
            if (t->id == d.track) name = "\"" + t->name + "\"";
        }
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "automation: the pass on " + name + "'s " +
                 (d.param == model::AutomationParam::Pan ? "pan" : "volume") +
                 " lane was not kept: it would hold " + std::to_string(d.points) +
                 " points, and a lane holds at most " +
                 std::to_string(model::kMaxAutomationPoints);
        post_event(e);
    }
    std::vector<model::Id> written;
    for (const PassWrite& w : pass_writes_.writes()) {
        if (std::find(written.begin(), written.end(), w.track) == written.end()) {
            written.push_back(w.track);
        }
    }
    pass_writes_.clear();
    bool changed = false;
    if (!edits.empty()) changed = apply_pass(edits);
    // Write falls back to Latch after a pass, as Pro Tools' does: also when
    // every lane of it was dropped, or the next Play in Write would write
    // over the lanes the notice above says were kept (#252 review).
    // WriteTrim falls back to Trim: Touch/Trim, as there is no Latch/Trim
    // yet (ADR-0027 §8 slice 5).
    bool mix_changed = false;
    for (const model::Id id : written) {
        const model::TrackMix* m = document_->current().mix.find(id);
        if (m == nullptr || (m->automation != model::AutomationMode::Write &&
                             m->automation != model::AutomationMode::WriteTrim)) {
            continue;
        }
        model::TrackMix latch = *m;
        latch.automation = m->automation == model::AutomationMode::Write
                               ? model::AutomationMode::Latch
                               : model::AutomationMode::Trim;
        model::ReplicationUpdate mu;
        std::string mwhy;
        if (document_->apply(model::SetMix{latch}, mu, mwhy)) {
            send_update(mu);
            mix_changed = true;
        }
    }
    if (changed || mix_changed) show_document(mix_changed);
    // Latch and Write ride over the document's static (apply_mix keeps it
    // out of the audio while rolling): the pass's end puts it back.
    apply_mix();
}

bool EngineControlServer::apply_pass(std::vector<model::EditAutomation>& edits) {
    if (edits.size() > model::kMaxCompoundMembers) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "automation: a pass wrote " + std::to_string(edits.size()) +
                 " lanes; only the first " + std::to_string(model::kMaxCompoundMembers) +
                 " were kept";
        post_event(e);
        edits.resize(model::kMaxCompoundMembers);
    }
    model::Compound pass;
    pass.label = kAutomationWriteLabel;
    for (model::EditAutomation& edit : edits) pass.ops.emplace_back(std::move(edit));
    model::ReplicationUpdate u;
    std::string why;
    if (document_->apply(pass, u, why)) {
        send_update(u);
        return true;
    }
    // Held, not the status line: the operator has to know that the pass
    // just ridden was not kept.
    api::EngineEvent e;
    e.kind = api::EventKind::Notice;
    e.text = "automation: the pass could not be written: " + why;
    post_event(e);
    return false;
}

void EngineControlServer::drop_pass() {
    if (pass_drain_.empty()) pass_drain_.resize(1024);
    while (session_.take_automation_writes(pass_drain_.data(), pass_drain_.size()) != 0) {
    }
    pass_writes_.clear();
    pass_open_ = 0;
    // Playback goes on through a Load: the rest of this roll is stamped with
    // the same pass, against tracks the new document numbers otherwise. By
    // the plan, not the pass number: a Play just before the Load can begin
    // its roll on the old document's plan after this has run.
    dropped_epoch_ = session_.plans().last_epoch();
    for (const auto& t : session_.tracks()) {
        t->set_touched(kAutoVolume, false);
        t->set_touched(kAutoPan, false);
    }
    // The returns' and the Master's touches too: a new session's bus may
    // reuse the row (ADR-0027 §10).
    for (uint32_t s = 0; s <= session_.master_strip(); ++s) session_.set_strip_touched(s, false);
    session_.forget_latches();
}

void EngineControlServer::resolve_records() {
    if (held_records_.empty() || playback_->record_requested()) return;
    DispatchResult result = DispatchResult::Ok;
    std::string message = playback_->take_record_error();
    if (!message.empty()) {
        result = DispatchResult::Failed;
    } else if (session_.transport().state() != TransportState::Recording) {
        // Withdrawn by a second press or a stop before the gate opened.
        result = DispatchResult::Failed;
        message = "cancelled";
    }
    for (const HeldReply& h : held_records_) reply(h.to, h.seq, result, message);
    held_records_.clear();
}

void EngineControlServer::pump_playback() {
    // A session whose reader has no thread (tests, tools) still plays: its
    // pass runs here, off the audio thread, as settle() does.
    if (!session_.reader().running()) session_.reader().run_pass();
    playback_->pump();
    publisher_->set_locating(playback_->locating());
    if (playback_->plans_published() != compensation_shown_for_) {
        compensation_shown_for_ = playback_->plans_published();
        const PlanReport& r = playback_->playing_report();
        publisher_->set_compensation(r.compensation_frames, r.compensation_shortfall_frames);
        for (std::size_t t = 0; t < r.track_latency.size(); ++t) {
            publisher_->set_track_latency(static_cast<uint32_t>(t), r.track_latency[t]);
        }
        for (std::size_t t = 0; t < r.track_shortfall.size(); ++t) {
            publisher_->set_track_shortfall(static_cast<uint32_t>(t), r.track_shortfall[t]);
        }
        for (std::size_t t = 0; t < r.track_stereo_out.size(); ++t) {
            publisher_->set_track_stereo_out(static_cast<uint32_t>(t), r.track_stereo_out[t] != 0);
        }
        publish_strip_latency(r);
    }
    // A take asked for behind the gate starts inside pump().
    publisher_->set_take(take_);
    follow_transport();
    follow_automation();
    resolve_records();
    // After the replies: a take whose range was already behind its first
    // block ends here, and resolve_records() would call that a cancel.
    if (session_.follow_punch_out()) {
        ++take_;
        publisher_->set_take(take_);
    }
}

bool EngineControlServer::playback_busy() const {
    return playback_->pending() || playback_->locating() || playback_->play_requested() ||
           playback_->record_requested() || !held_records_.empty() || !held_plays_.empty();
}

void EngineControlServer::install_latency_commands() {
    registry_.install("latency.measure",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          if (latency_fixed(why)) return false;
                          LatencyProbe& probe = session_.latency_probe();
                          if (probe.running()) {
                              why = "a latency measurement is already running; cancel it first";
                              return false;
                          }
                          uint32_t output = 0;
                          uint32_t input = 0;
                          if (!parse_latency_ports(ctx.argument, output, input, why)) return false;
                          LatencyProbe::Settings settings;
                          settings.output = output - 1;
                          settings.input = input - 1;
                          if (!probe.start(settings, &why)) return false;
                          measure_output_ = output;
                          measure_input_ = input;
                          measure_pings_ = settings.pings;
                          pings_said_ = 0;
                          latency_status_ = api::LatencyStatus::Measuring;
                          latency_text_ = "measuring out_" + std::to_string(output) + " to in_" +
                                          std::to_string(input) + ": 0 of " +
                                          std::to_string(measure_pings_) + " pings";
                          announce_latency();
                          return true;
                      }));
    registry_.install("latency.cancel",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (!session_.latency_probe().running()) {
                              why = "no latency measurement is running";
                              return false;
                          }
                          // The audio thread answers; follow_latency() says
                          // Cancelled when it has.
                          session_.latency_probe().cancel();
                          return true;
                      }));
    registry_.install("latency.set",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          if (latency_fixed(why)) return false;
                          if (session_.latency_probe().running()) {
                              why = "a latency measurement is running; cancel it to set the "
                                    "round trip by hand";
                              return false;
                          }
                          uint64_t frames = 0;
                          if (!parse_locate_frame(ctx.argument, frames, why)) return false;
                          if (frames > 0xFFFFFFFFull) frames = 0xFFFFFFFFull;
                          if (!session_.set_input_latency(static_cast<uint32_t>(frames), &why)) {
                              return false;
                          }
                          latency_source_ = api::LatencySource::Manual;
                          announce_latency();
                          keep_latency(static_cast<uint32_t>(frames), latency_source_);
                          return true;
                      }));
}

// The start reads the server's figure once, and it is 0 until an output is
// connected, which WirePlumber or the operator may do later (#152 N3).
// While no source gave L it is read again here, on the control thread: on
// JACK it walks the ports' connections, which allocates.
void EngineControlServer::follow_reported_latency() {
    if (audio_ == nullptr || latency_source_ != api::LatencySource::None) return;
    if (session_.latency_probe().running()) return;
    std::string why;
    if (latency_fixed(why)) return;
    const uint64_t now = steady_ms_now();
    if (now < next_reported_latency_ms_) return;
    next_reported_latency_ms_ = now + kReportedLatencyPeriodMs;
    const uint32_t reported = audio_->reported_latency();
    if (reported == 0 || !session_.set_input_latency(reported)) return;
    latency_source_ = api::LatencySource::Backend;
    announce_latency();
}

void EngineControlServer::follow_latency() {
    LatencyProbe& probe = session_.latency_probe();
    if (!probe.running()) return;
    LatencyProbe::Result r{};
    if (!probe.poll(r)) {
        const uint32_t heard = probe.pings_heard();
        if (heard != pings_said_ && heard <= measure_pings_) {
            pings_said_ = heard;
            latency_text_ = "measuring out_" + std::to_string(measure_output_) + " to in_" +
                            std::to_string(measure_input_) + ": " + std::to_string(heard) +
                            " of " + std::to_string(measure_pings_) + " pings";
            announce_latency();
        }
        return;
    }
    latency_text_ = LatencyProbe::describe(r, session_.config().sample_rate);
    switch (r.outcome) {
        case LatencyProbe::Outcome::Measured: latency_status_ = api::LatencyStatus::Measured; break;
        case LatencyProbe::Outcome::NoSignal: latency_status_ = api::LatencyStatus::NoSignal; break;
        case LatencyProbe::Outcome::Unstable: latency_status_ = api::LatencyStatus::Unstable; break;
        case LatencyProbe::Outcome::Discontinuity:
            latency_status_ = api::LatencyStatus::Discontinuity;
            break;
        case LatencyProbe::Outcome::NoPort: latency_status_ = api::LatencyStatus::NoPort; break;
        case LatencyProbe::Outcome::Cancelled:
            latency_status_ = api::LatencyStatus::Cancelled;
            break;
    }
    bool keep = false;
    if (r.outcome == LatencyProbe::Outcome::Measured) {
        // Measuring is refused during a take, but one may have started
        // since: L then stays as it was, and the operator is told why.
        std::string why;
        if (session_.set_input_latency(r.frames, &why)) {
            latency_source_ = api::LatencySource::Measured;
            keep = true;
        } else {
            latency_text_ += "; not applied: " + why;
        }
    }
    announce_latency();
    if (keep) keep_latency(r.frames, latency_source_);
}

}  // namespace sonora

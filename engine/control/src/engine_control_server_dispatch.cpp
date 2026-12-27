// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: one request from a client.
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

// The commands whose reply waits for the residency gate (ADR-0009, update
// "playback on the M4/M7 control server", item 4): an Ok for a take that
// never started is a lost take the operator was told is recording.
bool starts_a_take(const std::string& id) {
    return id == "transport.record" || id == "transport.toggle_record" || id == "transport.punch";
}

constexpr const char* kMeasuringRefusal =
    "a latency measurement is running; cancel it or let it finish before recording";

constexpr const char* kSaveAsRefusal =
    "a Save As is still copying the session to its new folder; record once it has finished";

bool changes_arming(const std::string& id) {
    return id == "track.toggle_arm" || id == "track.arm_all" || id == "track.disarm_all";
}

std::vector<model::Id> track_order(const model::Snapshot& s) {
    std::vector<model::Id> ids;
    ids.reserve(s.edit->tracks.size());
    for (const auto& t : s.edit->tracks) ids.push_back(t->id);
    return ids;
}

// Which send sits in which strip and slot, strips as the engine numbers
// them: the send state is indexed so (ADR-0022 §5), and a send added,
// removed or undone moves values onto another index.
std::vector<model::Id> send_layout(const model::Snapshot& s) {
    std::vector<model::Id> ids;
    const auto put = [&](const std::vector<model::Send>& sends) {
        for (const model::Send& sd : sends) {
            ids.push_back(sd.id);
            ids.push_back(sd.slot);
        }
        ids.push_back(0);
    };
    for (const auto& t : s.edit->tracks) put(t->sends);
    for (const model::Bus& b : s.edit->buses) {
        ids.push_back(b.id);
        put(b.sends);
    }
    return ids;
}

// §6.1's "as scanned": the session file stores the catalog's words, never
// the client's. From the catalog sent, or, as catalog_refusal accepts it,
// from a probe this run finished (finding 4 on #95: during a first cold
// scan every accepted insert is one of those).
void as_scanned(model::PluginRef& ref, const PluginScanner::Catalog& c) {
    if (const api::PluginInfo* p = catalog_find(c, ref.format, ref.id)) {
        ref.name = p->name;
        ref.version = p->version;
        return;
    }
    if (const plugin::probe::Record* best = c.any_probe(host_id(ref))) {
        ref.name = best->name.empty() ? ref.id : best->name;
        ref.version = best->version;
    }
}

void as_scanned(model::Operation& op, const PluginScanner::Catalog& c) {
    if (auto* a = model::get_if<model::AddInsert>(&op)) as_scanned(a->plugin, c);
    if (auto* r = model::get_if<model::ReplaceInsert>(&op)) as_scanned(r->plugin, c);
    if (auto* k = model::get_if<model::Compound>(&op)) {
        for (model::Member& m : k->ops) {
            if (auto* a = model::get_if<model::AddInsert>(&m)) as_scanned(a->plugin, c);
            if (auto* r = model::get_if<model::ReplaceInsert>(&m)) as_scanned(r->plugin, c);
        }
    }
}

}  // namespace

void EngineControlServer::handle(ClientId from, const std::string& bytes) {
    api::wire::Type type{};
    std::string error;
    // A message the codec refuses has no trustworthy seq to answer. It is a
    // client bug or a hostile peer, and the engine must not fall over
    // either way: the client is refused, the session never sees it.
    if (!api::wire::peek_type(bytes, type)) {
        refuse(from, "an empty message");
        return;
    }

    if (type == api::wire::Type::CommandRequest) {
        api::CommandRequest r;
        if (!api::wire::decode(bytes, r, error)) {
            refuse(from, "a command request that does not decode: " + error);
            return;
        }
        if (find_command(r.command) == nullptr) {
            reply(from, r.seq, DispatchResult::UnknownCommand, "");
            return;
        }
        if (!is_engine_command(r.command)) {
            reply(from, r.seq, DispatchResult::NotImplemented,
                  r.command + " is the interface's own command; the engine does not run it");
            return;
        }
        if (take_mix_assist(from, r)) return;
        if (take_about(from, r)) return;
        if (take_latency_report(from, r)) return;
        if (take_unused_media(from, r)) return;
        if (take_agent(from, r)) return;
        if (take_plugin_files(from, r)) return;
        CommandContext ctx;
        ctx.target = r.target;
        ctx.argument = r.argument;
        // The probe owns an output until its result arrives: a take started
        // now would lose that output's monitoring and could record the
        // impulses (#152 N2). Before anything else, so the refusal changes
        // nothing, a waiting play included. FakeEngine's start() says the
        // same.
        // Record-ready, Play is the take (ADR-0009 update of 2026-11-01,
        // record-ready): refused as a Record is, never held for plug-ins,
        // and answered from the gate.
        const bool takes =
            starts_a_take(r.command) ||
            (record_ready_ &&
             (r.command == "transport.play" || r.command == "transport.toggle_play") &&
             session_.transport().state() == TransportState::Stopped &&
             !playback_->play_requested() && !playback_->record_requested());
        const bool phone_play = r.command == "transport.playback_start";
        if ((takes || phone_play) && session_.latency_probe().running()) {
            reply(from, r.seq, DispatchResult::Failed,
                  takes ? kMeasuringRefusal : "a latency measurement is running; play once it has finished");
            return;
        }
        // A Save As copy is not paced by checkpoints (exFAT has no hard
        // links, so it may copy every take), and the take would land in the
        // folder being left (#164 review). FakeEngine's start() says the same.
        if (takes && save_as_in_flight_) {
            reply(from, r.seq, DispatchResult::Failed, kSaveAsRefusal);
            return;
        }
        // ADR-0288: a render's writes would compete with the take's.
        if (takes && consolidate_job_.active()) {
            reply(from, r.seq, DispatchResult::Failed, kConsolidateRecordRefusal);
            return;
        }
        // Play from a session just opened waits for its plug-ins, at most
        // the bound (the owner's decision of 2026-10-18); a second press, a
        // stop or a take withdraws it. Record never waits: capture is
        // pre-insert.
        const bool would_play = !takes &&
                                (r.command == "transport.play" || r.command == "transport.toggle_play" ||
                                 (phone_play && !record_ready_)) &&
                                session_.transport().state() == TransportState::Stopped &&
                                !playback_->play_requested() && !playback_->record_requested();
        if (!held_plays_.empty()) {
            if (r.command == "transport.play" || phone_play) {
                // Pressed again while one waits: both answered together.
                held_plays_.push_back({from, r.seq, r.command, ctx});
                return;
            }
            // Only a second space, a stop or a take withdraws the waiting
            // play (the owner's rule); any other transport command (a
            // return to zero, a locate) runs and the play still waits.
            if (r.command == "transport.toggle_play") {
                release_plays(true);
                reply(from, r.seq, DispatchResult::Ok, "");
                return;
            }
            if (r.command == "transport.stop" || r.command == "transport.playback_stop" ||
                starts_a_take(r.command)) {
                release_plays(true);
            }
            // Ready, the waiting play would become a take nobody asked for.
            if (r.command == "transport.record_ready" && !held_plays_.empty()) {
                reply(from, r.seq, DispatchResult::Failed,
                      "a play is waiting for its plug-ins: stop first, then press Record");
                return;
            }
        }
        if (would_play && plugins_loading()) {
            held_plays_.push_back({from, r.seq, r.command, ctx});
            // Said once per wait, to the clients attached now, never kept
            // for one that attaches later: it is not standing (#83 review
            // item 2). The count is bounded by the total, whatever a Load
            // reset meanwhile.
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            const uint32_t loading = hosting_->loading();
            const uint32_t total = std::max(hosting_->loading_total(), loading);
            e.text = "Loading plug-ins (" + std::to_string(total - loading) + " of " + std::to_string(total) +
                     "): play starts when they are ready";
            post_transient(e);
            return;
        }
        // Arming names an engine track by position, which belongs to another
        // document track until the plan that moves them plays (ADR-0023 §4).
        if (changes_arming(r.command) && playback_->tracks_moving()) {
            reply(from, r.seq, DispatchResult::Failed,
                  "the tracks are being rearranged; arm again in a moment");
            return;
        }
        std::string why;
        const DispatchResult d = registry_.dispatch(r.command, ctx, why);
        publisher_->set_take(take_);
        publisher_->set_record_ready(record_ready_);
        // A stop just dispatched closed a take: placed now, so the reply
        // follows its RecordTake updates. Placement comes from the disk
        // thread's report of each file, not from arming.
        follow_transport();
        if (d == DispatchResult::Ok && changes_arming(r.command)) {
            playback_->apply_monitoring(document_->current());
            say_stereo_left_unarmed(r.command, ctx);
        }
        if (d == DispatchResult::Ok && takes && playback_->record_requested()) {
            held_records_.push_back({from, r.seq});
        } else {
            reply(from, r.seq, d, why);
        }
        // A second press or a stop may have withdrawn a take still waiting.
        resolve_records();
        return;
    }

    if (type == api::wire::Type::ParameterChange) {
        api::ParameterChange c;
        if (!api::wire::decode(bytes, c, error)) {
            refuse(from, "a parameter change that does not decode: " + error);
            return;
        }
        // A send's level or an aux's gain, by model id (ADR-0022 update of
        // 2026-10-31): live, as a track's fader, and saved by the
        // SetSendMix or SetBusMix the release sends.
        if (c.param == api::ParamId::SendLevel || c.param == api::ParamId::AuxGain) {
            const bool aux = c.param == api::ParamId::AuxGain;
            if (!(c.value >= 0.0f && c.value <= 4.0f)) {
                reply(from, c.seq, DispatchResult::Failed,
                      aux ? "aux gain must be from 0 to 4 (linear)"
                          : "send level must be from 0 to 4 (linear)");
                return;
            }
            const model::Snapshot& doc = document_->current();
            const PlaybackController::Ride ride = aux ? playback_->ride_aux(doc, c.id, c.value)
                                                      : playback_->ride_send(doc, c.id, c.value);
            if (ride == PlaybackController::Ride::Missing) {
                reply(from, c.seq, DispatchResult::Failed,
                      (aux ? "there is no aux bus " : "there is no send ") + std::to_string(c.id));
                return;
            }
            // An aux return's gesture holds it off its volume lane in Touch,
            // Latch and Write (ADR-0027 §10); a send has no ride writes yet.
            if (aux && (c.gesture == api::Gesture::Touch || c.gesture == api::Gesture::Release)) {
                playback_->touch_strip(doc, c.id, c.gesture == api::Gesture::Touch);
            }
            send_riders_[c.id] = from;
            reply(from, c.seq, DispatchResult::Ok, "");
            return;
        }
        if (c.track >= session_.tracks().size()) {
            reply(from, c.seq, DispatchResult::Failed,
                  "there is no track " + std::to_string(c.track + 1));
            return;
        }
        // Written as an atomic the audio thread already reads; a NaN would
        // reach every sample of the track, so it is refused here.
        const bool pan = c.param == api::ParamId::Pan;
        // The trim fader is the volume fader since protocol 124 (ADR-0373).
        if (c.param == api::ParamId::VolumeTrim) {
            reply(from, c.seq, DispatchResult::Failed, api::kVolumeTrimRefusal);
            return;
        }
        if (pan && !(c.value >= -1.0f && c.value <= 1.0f)) {
            reply(from, c.seq, DispatchResult::Failed, "pan must be from -1 to 1");
            return;
        }
        if (!pan && !(c.value >= 0.0f && c.value <= 4.0f)) {
            reply(from, c.seq, DispatchResult::Failed, "gain must be from 0 to 4 (linear)");
            return;
        }
        // The track at that row is on another engine track until the plan
        // that moves them plays (ADR-0023 §4): the step is dropped, and the
        // next one, a few milliseconds on, lands where it should.
        if (!playback_->tracks_moving()) {
            Track& t = *session_.tracks()[c.track];
            if (pan) {
                t.set_pan(c.value);
            } else {
                t.set_gain(c.value);
            }
        }
        // A touch holds the parameter off its lane in Touch, Latch and
        // Write until its release (ADR-0027 §3), even through a move: a
        // dropped release would hold it until the client leaves.
        const uint8_t param = pan ? kAutoPan : kAutoVolume;
        if (c.gesture == api::Gesture::Touch || c.gesture == api::Gesture::Release) {
            playback_->touch(document_->current(), c.track, param,
                             c.gesture == api::Gesture::Touch);
        }
        riders_[c.track] = from;
        reply(from, c.seq, DispatchResult::Ok, "");
        return;
    }

    if (type == api::wire::Type::PluginParameterChange) {
        api::PluginParameterChange c;
        if (!api::wire::decode(bytes, c, error)) {
            refuse(from, "a plugin parameter change that does not decode: " + error);
            return;
        }
        if (!hosting_) {
            reply(from, c.seq, DispatchResult::NotImplemented, kNoHosting);
            return;
        }
        // Resolved by key against the running instance's own table (§8).
        std::string why;
        const bool ok = hosting_->set_param(c.insert, c.key, c.value, why);
        reply(from, c.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? "" : why);
        return;
    }

    if (type == api::wire::Type::ModelRequest) {
        api::ModelRequest m;
        if (!api::wire::decode(bytes, m, error)) {
            refuse(from, "a model request that does not decode: " + error);
            return;
        }
        if (m.action == api::ModelAction::DiscardAutosave) {
            std::string refused;
            if (!discard_as_load(m, refused)) {
                reply(from, m.seq, DispatchResult::Failed, refused);
                return;
            }
        }
        model::ReplicationUpdate u;
        std::string why;
        bool ok = false;
        DispatchResult refusal = DispatchResult::Failed;
        // A Load's: the session folder it entered, and what recovery there said.
        std::vector<std::string> entry_notices;
        bool entered = false;
        // Faders are written from the document only when it changed what
        // they hold, whichever request changed it: a fader ride sent as a
        // ParameterChange must not snap back on an unrelated edit. A change
        // of track order or of the track set counts too: engine track i
        // plays the document's track i in display order.
        bool mix_changed = false;
        // ADR-0296: an Apply that changes only values the atomics or a
        // running chain's store carry (revision_kind.h).
        bool keeps_plan_edit = false;
        const std::vector<model::Id> order_before = track_order(document_->current());
        const std::vector<model::Id> sends_before = send_layout(document_->current());
        const model::MixState mix_before = document_->current().mix;
        const std::vector<model::Vca> vcas_before = document_->current().edit->vcas;
        switch (m.action) {
            case api::ModelAction::Apply: {
                model::Operation op;
                if (!model::decode_operation(m.op, op, why)) break;
                if (!relinks_into_folder(op, why)) break;
                if (scanner_) as_scanned(op, *scanner_->catalog());
                keeps_plan_edit = keeps_plan(op);
                // Asked of each member of a compound with the state the
                // members before it made (ADR-0009 update 2026-10-14).
                bool no_host = false;
                const model::MemberCheck check = [&](const model::Snapshot& at,
                                                     model::MemberRef member) {
                    if (std::string refusal = catalog_refusal(at, member); !refusal.empty()) {
                        no_host = !scanner_;
                        return refusal;
                    }
                    if (std::string refusal = transport_refusal(at, member); !refusal.empty()) {
                        return refusal;
                    }
                    // Accepted, it would leave the plan unbuildable: the
                    // engine sizes its buses when it starts (ADR-0022 §8).
                    if (member.holds<model::AddBus>() &&
                        at.edit->buses.size() >= session_.max_buses()) {
                        return "the engine was started with room for " +
                               std::to_string(session_.max_buses()) +
                               " aux buses, and this session has them all (limit: max_buses)";
                    }
                    if (std::string refusal = structure_refusal(at, member); !refusal.empty()) {
                        return refusal;
                    }
                    if (std::string refusal = relink_refusal(member); !refusal.empty()) {
                        return refusal;
                    }
                    if (std::string refusal =
                            playlist_refusal(*at.edit, model::active_playlist_changes(at, member));
                        !refusal.empty()) {
                        return refusal;
                    }
                    // Even one that leaves the document as it was: it ends a
                    // ride whose last ParameterChange need not be its value.
                    if (member.holds<model::SetMix>() || member.holds<model::SetMonitorBus>()) {
                        mix_changed = true;
                    }
                    return std::string();
                };
                ok = document_->apply(op, u, why, check);
                if (ok) preset_steps_.applied(op, document_->current().revision);
                if (!ok && no_host) refusal = DispatchResult::NotImplemented;
                break;
            }
            case api::ModelAction::Undo:
            case api::ModelAction::Redo: {
                const bool undo = m.action == api::ModelAction::Undo;
                why = step_refusal(undo);
                if (!why.empty()) break;
                if (step_mix_assist(undo, u, ok, why)) break;
                const std::uint64_t from = document_->current().revision;
                ok = step_history(undo, u, why);
                // Another step moved; the values the Mix Assistant left did not.
                if (ok && mix_assist_) mix_assist_->rebase(from, document_->current().revision);
                break;
            }
            case api::ModelAction::Resync:
                // Answered after its Snapshot, with the encoder's reason if
                // there is none. A resync is the asker's alone; every other
                // replica is in step.
                send_snapshot({from}, m.seq);
                // The asker may be resyncing after a lost link, with a ride's
                // last step still in the gain atomics; the plan is unchanged.
                apply_mix();
                return;
            case api::ModelAction::LoadPart: {
                LoadInParts& l = loads_[from];
                if (!l.parts) {
                    l.parts = std::make_unique<model::LoadParts>(opts_.midi_max_entries);
                }
                std::string part_why;
                if (l.refused.empty() && !l.parts->add(m.op, part_why)) {
                    l.refused = "a part of the session was refused: " + part_why;
                    l.parts = std::make_unique<model::LoadParts>(0);
                }
                reply(from, m.seq, l.refused.empty() ? DispatchResult::Ok : DispatchResult::Failed,
                      l.refused);
                return;
            }
            case api::ModelAction::Load: {
                ok = load(from, m, why, entry_notices, entered);
                loads_.erase(from);
                mix_changed = true;
                break;
            }
            case api::ModelAction::FlushPluginState:
                // Answered by flush_plugin_state() or, with hosting, once the
                // states are written and named (finish_flush()).
                if (!flush_plugin_state(from, m, why)) reply(from, m.seq, DispatchResult::Failed, why);
                return;
            case api::ModelAction::Save:
                // Answered by follow_saver() once the saver is done.
                if (!save(from, m, why)) reply(from, m.seq, DispatchResult::Failed, why);
                return;
            case api::ModelAction::SaveAs:
                // Answered by finish_save_as() once the saver is done.
                if (!save_as(from, m, why)) reply(from, m.seq, DispatchResult::Failed, why);
                return;
            case api::ModelAction::DiscardAutosave:
                // Turned into a Load of the saved file above.
                break;
        }
        reply(from, m.seq, ok ? DispatchResult::Ok : refusal, ok ? "" : why,
              ok && m.action == api::ModelAction::Load ? restored_at_ms_ : 0);
        if (ok) {
            if (m.action == api::ModelAction::Load) {
                ++session_generation_;
                file_paths_.clear();
                announce_tonematch_assets();
                if (entered) {
                    for (const std::string& line : entry_notices) {
                        api::EngineEvent e;
                        e.kind = api::EventKind::Notice;
                        e.text = line;
                        post_event(e);
                    }
                    // Numbered from the folder entered, as at start.
                    take_ = session_.next_free_take();
                    publisher_->set_take(take_);
                    announce_folder();
                }
                std::vector<ClientId> everyone;
                for (const auto& [id, c] : clients_) everyone.push_back(id);
                send_snapshot(everyone);
            } else {
                std::string out;
                api::wire::encode(to_wire(u), out);
                send(out);
            }
            // The faders' part of the mix only: an insert's bypass or
            // parameters are not what the Track atomics hold.
            const model::MixState& mix_after = document_->current().mix;
            mix_changed = mix_changed || !(mix_after.bus == mix_before.bus) ||
                          !(mix_after.tracks == mix_before.tracks) ||
                          track_order(document_->current()) != order_before ||
                          !(mix_after.buses == mix_before.buses) ||
                          !(mix_after.sends == mix_before.sends) ||
                          !(mix_after.vcas == mix_before.vcas) ||
                          document_->current().edit->vcas != vcas_before ||
                          send_layout(document_->current()) != sends_before;
            // Chains from the document diff (undo, redo, active, values
            // included), before the plan is built from it.
            if (hosting_) hosting_->show(document_->current(), m.action == api::ModelAction::Load);
            if (m.action == api::ModelAction::Load) {
                plugin_graphs_.clear();
                // The new session's faults are said again, even one the
                // last session had.
                unplayable_said_.clear();
                open_deadline_ms_ = steady_ms_now() + opts_.plugin_open_wait_ms;
                if (loop_preview_) loop_preview_->stop(api::LoopPreviewEnd::Closed);
                if (mix_assist_) mix_assist_->reset();
                preset_steps_.reset();
                if (agent_) agent_->session_opened();
                // The last session's offer is not this one's, nor its bounce:
                // stopped, its file removed, its standing event dropped.
                const bool bounce_was_running = bounce_job_.abandon();
                bounce_.clear();
                bounce_said_ = 0;
                if (bounce_was_running) {
                    announce_bounce(api::BounceState::Cancelled, 0, 0,
                                    "the session was closed; the bounce was stopped");
                }
                if (stems_job_.abandon()) {
                    announce_bounce(api::BounceState::Cancelled, 0, 0,
                                    "the session was closed; the stem export was stopped");
                }
                // A render rolling the old session's chain prints nothing
                // for the new one: stopped (its destructor removes the
                // file), its standing event dropped.
                const bool render_was_running = render_ != nullptr || render_waiting_;
                if (render_was_running) {
                    const model::Id track = render_ ? render_->request().track : render_waiting_->track;
                    if (render_) render_->cancel();
                    render_.reset();
                    render_waiting_.reset();
                    render_event_.clear();
                    render_said_ = 0;
                    announce_render(api::RenderState::Cancelled, 0, track,
                                    "the session was closed; the render was stopped");
                }
                if (!render_was_running) {
                    render_event_.clear();
                    render_said_ = 0;
                }
                // A copy for the old session's region: stopped and removed.
                if (elastic_) elastic_->abandon();
                // Nothing the old session's chase heard carries over.
                if (ltc_) ltc_->session_opened();
                withdraw_orphans();
                offer_orphans();
            }
            if (!keeps_plan_edit) {
                show_document(mix_changed);
            } else if (mix_changed) {
                apply_mix();
            }
            show_inserts(m.action == api::ModelAction::Load);
            warn_midi_budget();
        }
        return;
    }

    if (type == api::wire::Type::EngineSettingsSet) {
        handle_settings(from, bytes);
        return;
    }

    // Hello, a reply, an event or an update: the engine's own messages,
    // which no client sends.
    refuse(from, "a message only the engine sends (type " +
                     std::to_string(static_cast<unsigned>(type)) + ")");
}

}  // namespace sonora

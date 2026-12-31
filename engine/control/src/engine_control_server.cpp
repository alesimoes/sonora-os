// SPDX-License-Identifier: GPL-3.0-or-later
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
#include "sonora/model/click_strip_edit.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/monitor_section_commands.h"
#include "sonora/balance_commands.h"
#include "sonora/monitor_tap_commands.h"
#include "sonora/monitor_tap_follower.h"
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
#include "sonora/unused_media_service.h"

namespace sonora {

namespace {

// The loop mode commands on the document's transport (ADR-0016, updates
// "the loop on switch", "loop record as a record mode" and "Logic's cycle
// area"). Pro Tools loops the timeline selection, so one sent as the
// argument becomes the range when Loop Playback or Loop Record turns on;
// turned off, the range stays for the next time. Logic's Cycle is one switch
// for both and keeps the cycle area, so it sets both modes from loop
// playback's and takes the selection only when no area is set; with neither,
// it refuses rather than show Cycle on over nothing, where R would record a
// straight take. Set Locators by Selection and Enable Cycle (Cmd+U) always
// makes the selection the area and turns both on. FakeEngine's handler is
// the same.
bool toggle_loop_mode(const std::string& id, model::Transport& tr, const std::string& selection,
                      std::string& why) {
    const auto adopt = [&]() {
        uint64_t from = 0;
        uint64_t to = 0;
        if (!parse_play_range(selection, from, to, why)) return false;
        tr.loop = {{static_cast<model::Frames>(from), static_cast<model::Frames>(to)}};
        return true;
    };
    if (id == "transport.cycle_selection") {
        if (selection.empty()) {
            why = "no selection to set the cycle area from";
            return false;
        }
        if (!adopt()) return false;
        tr.loop_playback = tr.loop_record = true;
        return true;
    }
    if (id == "transport.toggle_cycle") {
        tr.loop_playback = tr.loop_record = !tr.loop_playback;
        if (!tr.loop_playback || tr.loop[1] > tr.loop[0]) return true;
        if (selection.empty()) {
            why = "no cycle area: select a range first";
            return false;
        }
        return adopt();
    }
    bool& mode = id == "transport.toggle_loop_record" ? tr.loop_record : tr.loop_playback;
    mode = !mode;
    if (!mode || selection.empty()) return true;
    return adopt();
}

// The punch range and the rolls, edited one field at a time on the
// engine's own document (ADR-0016, update "transport settings at the
// authority"): an interface sends what changed, never a copy of settings
// its replica may hold stale. FakeEngine's handler is the same.
bool edit_transport_field(const std::string& id, model::Transport& tr, uint32_t rate,
                          const std::string& argument, std::string& why) {
    if (id == "transport.punch_selection") {
        if (argument.empty()) {
            why = "no selection to set the punch range from; select a range first";
            return false;
        }
        // C3: refused here rather than at R.
        if (tr.loop_record) {
            why = "loop record is on, and a take cannot both loop and punch; turn Loop Record "
                  "off first";
            return false;
        }
        uint64_t from = 0;
        uint64_t to = 0;
        if (!parse_play_range(argument, from, to, why)) return false;
        tr.punch = {{static_cast<model::Frames>(from), static_cast<model::Frames>(to)}};
        return true;
    }
    if (id == "transport.clear_punch") {
        if (tr.punch[1] <= tr.punch[0]) {
            why = "no punch range to clear";
            return false;
        }
        tr.punch = {{0, 0}};
        return true;
    }
    // ADR-0043: three record switches, flipped one each. Input Only is a
    // monitor decision and may change under a take; the other two change how
    // the next take starts (take_punch_refusal()).
    if (id == "transport.toggle_input_only") {
        tr.input_only = !tr.input_only;
        return true;
    }
    if (id == "transport.toggle_pre_post_roll") {
        tr.rolls_on = !tr.rolls_on;
        return true;
    }
    if (id == "transport.toggle_quick_punch") {
        tr.quick_punch = !tr.quick_punch;
        return true;
    }
    const bool pre = id == "transport.set_pre_roll";
    if (argument.empty()) {
        why = pre ? "no pre-roll given" : "no post-roll given";
        return false;
    }
    uint64_t frames = 0;
    if (!parse_locate_frame(argument, frames, why)) return false;
    const uint64_t most = static_cast<uint64_t>(model::kMaxRollSeconds) * rate;
    if (frames > most) {
        why = std::string(pre ? "a pre-roll" : "a post-roll") + " goes up to " +
              std::to_string(model::kMaxRollSeconds) + " seconds (" + std::to_string(most) +
              " frames at " + std::to_string(rate) + " Hz); " + argument + " is past that";
        return false;
    }
    (pre ? tr.pre_roll : tr.post_roll) = static_cast<model::Frames>(frames);
    return true;
}

static_assert(api::kInsertSlots == model::kInsertSlots,
              "the state block has a slot for every insert slot the model has");

// Q3 (owner, 2026-10-19): never during a take.
const char* const kNoRescanWhileRecording =
    "not during a take: a plug-in scan runs plug-in code; stop the transport, then rescan";

// plugin.block and plugin.unblock: "<lv2|vst3> <id>", the id as the
// catalog names it (a VST3 class id without "vst3:").
bool parse_plugin_argument(const std::string& arg, model::PluginRef& out, std::string& why) {
    const auto space = arg.find(' ');
    const std::string format = arg.substr(0, space);
    const std::string id = space == std::string::npos ? std::string() : arg.substr(space + 1);
    if ((format != "lv2" && format != "vst3") || id.empty() || id.find(' ') != std::string::npos) {
        why = "name the plug-in as \"lv2 <uri>\" or \"vst3 <class id>\"";
        return false;
    }
    out.format = format == "vst3" ? model::PluginFormat::Vst3 : model::PluginFormat::Lv2;
    out.id = id;
    return true;
}

}  // namespace

EngineControlServer::EngineControlServer(Session& session, backend::AudioBackend* audio,
                                         Options options)
    : session_(session), audio_(audio), opts_(std::move(options)) {
    const auto n = static_cast<uint32_t>(session.tracks().size());
    if (opts_.state_memory != nullptr) {
        block_ = opts_.state_memory;
        block_bytes_ = opts_.state_memory_bytes;
    } else {
        own_block_ = api::StateBlockMemory(n, session.max_buses());
        block_ = own_block_.data();
        block_bytes_ = own_block_.bytes();
    }
    state_ready_ =
        writer_.init(block_, block_bytes_, n, n, opts_.publish_period_ns, session.max_buses());
    if (!state_ready_) {
        // Memory the caller got wrong: the server still runs, on a block of
        // its own, rather than writing past the end of theirs.
        own_block_ = api::StateBlockMemory(n, session.max_buses());
        block_ = own_block_.data();
        block_bytes_ = own_block_.bytes();
        writer_.init(block_, block_bytes_, n, n, opts_.publish_period_ns, session.max_buses());
    }
    publisher_ = std::make_unique<StatePublisher>(session_, audio_, writer_,
                                                  opts_.publish_period_ns);

    // From the folder, not from 1: systemd restarts the engine every time it
    // exits, and a counter that started over numbered the next take like the
    // last session's first one.
    take_ = session_.next_free_take();
    publisher_->set_take(take_);
    document_ = std::make_unique<model::Document>(
        opts_.initial_document ? *opts_.initial_document : engine_document(session_),
        model::History::kDefaultBudget, opts_.midi_max_entries);
    playback_ = std::make_unique<PlaybackController>(session_);
    monitor_follower_ = std::make_unique<MonitorTapFollower>(
        session_.monitor_tap(), static_cast<uint32_t>(session_.tracks().size()),
        session_.max_buses());
    balance_ = std::make_unique<BalanceService>(session_.balance_tap(), session_.transport(),
                                                session_.config().sample_rate,
                                                static_cast<uint32_t>(session_.tracks().size()),
                                                session_.max_buses());
    playback_->set_input_monitoring(opts_.input_monitoring);
    DiskThread& disk = session_.disk();
    saver_ = std::make_unique<SessionSaver>([&disk]() { return disk.checkpoints(); },
                                            [this]() {
                                                {
                                                    std::lock_guard<std::mutex> lock(mutex_);
                                                    save_ready_ = true;
                                                }
                                                wake_.notify();
                                            },
                                            std::chrono::milliseconds(2), opts_.save_sync_directory,
                                            opts_.backups);
    saver_->set_autosave_keep(opts_.autosave_keep);
    // Read as the take starts, which with the residency gate is in pump(),
    // on this thread: the range then is the one the operator last set.
    install_session_commands(registry_, session_, take_, quit_, opts_.may_record,
                             playback_.get(),
                             [this](PunchRange& range) {
                                 return document_punch(document_->current(), range);
                             },
                             [this](std::size_t engine_track, std::string& why) {
                                 return may_arm_track(document_->current(), engine_track, why);
                             },
                             [this](LoopRange& loop, std::string& refusal) {
                                 // The session's measured or given round
                                 // trip (ADR-0019 §4).
                                 if (document_loop(document_->current(),
                                                   session_.input_latency(), loop, refusal)) {
                                     return true;
                                 }
                                 if (!refusal.empty()) {
                                     api::EngineEvent e;
                                     e.kind = api::EventKind::Notice;
                                     e.text = refusal;
                                     post_event(e);
                                 }
                                 return false;
                             },
                             &record_ready_,
                             [this](std::size_t engine_track) {
                                 const model::Snapshot doc = document_->current();
                                 return arm_peer_tracks(*doc.edit, engine_track);
                             },
                             [this]() { return document_->current().settings.transport.quick_punch; });
    if (!opts_.plugin_host.empty()) {
        // For the engine process's life (amendment of 2026-10-19, item 3):
        // its catalog outlives a backend activation.
        PluginScannerConfig sc;
        sc.host_path = opts_.plugin_host;
        sc.bundles = opts_.plugin_bundles;
        sc.cache_path = opts_.plugin_cache;
        sc.block_list_path = opts_.plugin_block_list;
        sc.build_id = opts_.plugin_build_id;
        sc.wine_prefix = opts_.plugin_wine_prefix;
        sc.wine_prefix_command = opts_.plugin_wine_prefix_command;
        sc.wine_server_wait_command = opts_.plugin_wine_server_wait_command;
        sc.scan_at_start = opts_.plugin_scan_at_start;
        sc.max_probes = opts_.plugin_probe_slots;
        scanner_ = std::make_unique<PluginScanner>(sc);
        FactoryPresetReaderConfig rc;
        rc.host_path = sc.host_path;
        rc.bundles = sc.bundles;
        rc.timeout_ms = sc.probe_timeout_ms;
        preset_reader_ = std::make_unique<FactoryPresetReader>(std::move(rc));
        registry_.install("plugin.rescan", ExplainingHandler([this](const CommandContext&, std::string& why) {
                              // Item 5 and Q3: answered when queued, not when
                              // it ends, and never during a take.
                              if (session_.transport().state() == TransportState::Recording ||
                                  playback_->record_requested()) {
                                  why = kNoRescanWhileRecording;
                                  return false;
                              }
                              // A rescan is the operator's retry for presets
                              // that crashed their reader.
                              preset_reader_->forget_blocked();
                              scanner_->rescan();
                              return true;
                          }));
        // The operator's block list (ADR-0012, amendment of 2026-11-03).
        // Allowed during a take: blocking runs nothing, and an unblocked
        // plug-in waits for the take to end before it is probed. A chain
        // already running keeps its plug-in until it next starts.
        const auto block_handler = [this](bool blocked) {
            return ExplainingHandler([this, blocked](const CommandContext& ctx, std::string& why) {
                model::PluginRef ref;
                if (!parse_plugin_argument(ctx.argument, ref, why)) return false;
                const auto& c = scanner_->catalog();
                const std::string id = host_id(ref);
                const api::PluginInfo* p = catalog_find(*c, ref.format, ref.id);
                const bool listed = c->blocked.count(id) != 0;
                if (!p && !listed) {
                    why = "no plug-in " + ref.id + " is in the catalog";
                    return false;
                }
                if (blocked && !listed && c->blocked.size() >= kMaxBlockedPlugins) {
                    why = "the plug-in block list is full (" + std::to_string(kMaxBlockedPlugins) + ")";
                    return false;
                }
                scanner_->set_blocked(id, p ? p->name : std::string(), blocked);
                return true;
            });
        };
        registry_.install("plugin.block", block_handler(true));
        registry_.install("plugin.unblock", block_handler(false));
    }
    // Recovered and orphan takes (session-format.md, "Crash recovery"):
    // placed only when the operator says so, as one undo step per take.
    registry_.install("session.place_recovered",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (orphans_.takes.empty()) {
                              why = "no recovered takes are waiting to be placed";
                              return false;
                          }
                          if (takes_in_flight()) {
                              why = "recovered takes are placed while stopped; stop the take first";
                              return false;
                          }
                          const OrphansPlaced placed =
                              place_orphan_takes(*document_, session_, orphans_);
                          for (const auto& u : placed.updates) send_update(u);
                          for (const std::string& notice : placed.notices) {
                              api::EngineEvent e;
                              e.kind = api::EventKind::Notice;
                              e.text = notice;
                              post_event(e);
                          }
                          withdraw_orphans();
                          if (!placed.updates.empty()) show_document(false);
                          return true;
                      }));
    registry_.install("session.leave_recovered",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (orphans_.takes.empty()) {
                              why = "no recovered takes are waiting to be placed";
                              return false;
                          }
                          // Left in Audio Files, never deleted, and
                          // remembered with the session, so the same
                          // takes are not offered at every open.
                          model::SetSettings op{document_->current().settings};
                          if (leave_orphan_takes(op.settings, orphans_)) {
                              model::ReplicationUpdate u;
                              if (!document_->apply(model::Operation{std::move(op)}, u, why)) {
                                  why = "the takes could not be remembered as left: " + why;
                                  return false;
                              }
                              send_update(u);
                          }
                          withdraw_orphans();
                          return true;
                      }));
    // Bounce Mix (ui.mixer.bounce): the render runs on a worker, or on the
    // live audio thread's tap, never here; this thread starts it and says how
    // it ended (follow_bounce()).
    registry_.install("mix.bounce",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          api::BounceOptions o;
                          if (!api::parse_bounce_argument(ctx.argument, o, why)) return false;
                          // ADR-0305: offline runs the inserts; one that runs
                          // in real time only turns the bounce real time, said.
                          const auto inserts = offline_inserts_env();
                          std::string mode_reason;
                          // tap=prefader: the track's own inserts decide (ADR-0315).
                          const StemsPlan alone{};
                          if (!o.each) o.mode = choose_bounce_mode(bounce_render_snapshot(document_->current(), o, alone), o, inserts.get(), mode_reason);
                          if (bounce_job_.active() || stems_job_.exporting()) {
                              why = "a bounce is already running; cancel it or wait for it";
                              return false;
                          }
                          if (takes_in_flight()) {
                              why = "stop recording before bouncing";
                              return false;
                          }
                          if (o.mode == api::BounceMode::RealTime &&
                              (session_.transport().state() != TransportState::Stopped ||
                               playback_busy())) {
                              why = "stop the transport before bouncing in real time";
                              return false;
                          }
                          if (o.mode == api::BounceMode::RealTime && hosting_ && hosting_->reconfiguring()) {
                              why = "a plug-in setting is still being applied; bounce again in a moment";
                              return false;
                          }
                          const model::Snapshot now = document_->current();
                          // ADR-0263: a source renders the solo copy of its stem.
                          StemsPlan plan;
                          if (!bounce_source_plan(now, o, plan, why)) return false;
                          if (!plan.stems.empty() && o.mode == api::BounceMode::RealTime) {
                              why = o.pre_fader ? "a pre-fader render runs offline; " + mode_reason
                                                : "a source other than the main mix renders offline; "
                                                  "real time records the live main mix only";
                              return false;
                          }
                          const model::Snapshot render = bounce_render_snapshot(now, o, plan);
                          // ADR-0301: no deliverable with a silent hole in it.
                          // The warm-up is played too (ADR-0302), so it counts.
                          why = missing_source::render_refusal(render, *session_.folder(),
                                                               bounce_detail::roll_from(o), o.end,
                                                               "bounce");
                          if (!why.empty()) return false;
                          if (o.each) return start_each_bounce(now, o, plan, why);
                          if (!bounce_check(render, o, why, inserts.get())) return false;
                          bounce_said_ = 0;
                          // Before the roll; a refused start is undone by the next turn.
                          if (hosting_) hosting_->set_printing(o.mode == api::BounceMode::RealTime);
                          if (!bounce_job_.start(session_, *playback_, render, *session_.folder(),
                                                 o, why, inserts)) {
                              return false;
                          }
                          if (!mode_reason.empty()) {
                              api::EngineEvent e;
                              e.kind = api::EventKind::Notice;
                              e.text = mode_reason;
                              post_event(e);
                          }
                          announce_bounce(api::BounceState::Running, 0, 0, "");
                          return true;
                      }));
    registry_.install("mix.bounce_cancel",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          // One export at a time: this cancels whichever runs.
                          if (stems_job_.active()) {
                              stems_job_.cancel();
                              return true;
                          }
                          if (!bounce_job_.active()) {
                              why = "no bounce is running";
                              return false;
                          }
                          bounce_job_.cancel();
                          return true;
                      }));
    BounceDropoutSources dropout_sources;
    dropout_sources.xruns = [this]() -> uint64_t { return audio_ != nullptr ? audio_->xruns() : 0; };
    dropout_sources.plugin_late = [this]() {
        return plugin_refused_total() + plugin_late_total();
    };
    bounce_job_.set_dropout_sources(std::move(dropout_sources));
    StemsCommandDeps stems;
    stems.bounce = &bounce_gate_;
    stems.snapshot = [this]() { return document_->current(); };
    stems.session_dir = [this]() {
        const auto folder = session_.folder();
        return folder ? *folder : std::string();
    };
    stems.recording = [this]() { return takes_in_flight(); };
    stems.announce = [this](api::BounceState state, uint32_t permille, uint64_t files,
                            const std::string& text) {
        announce_bounce(state, permille, files, text);
    };
    stems_job_.set_declick_frames(session_.config().playback.declick_frames);
    install_stems_commands(registry_, stems_job_, std::move(stems));
    // Elastic audio (ADR-0136): a worker stretches, tick() places the copy.
    // Without a stretcher in the build nothing is installed.
    elastic::ElasticCommandDeps elastic_deps;
    elastic_deps.document = document_.get();
    elastic_deps.session_dir = [this]() {
        const auto folder = session_.folder();
        return folder ? *folder : std::string();
    };
    elastic_deps.recording = [this]() { return takes_in_flight(); };
    elastic_deps.changed = [this](const std::vector<model::ReplicationUpdate>& updates) {
        document_changed_by_engine(updates);
    };
    elastic_deps.announce = [this](api::RenderState state, uint32_t permille, model::Id track,
                                   const std::string& text) {
        announce_render(state, permille, track, text);
    };
    elastic::install_elastic_commands(registry_, elastic_, elastic::library_stretcher(),
                                      std::make_unique<elastic::PeakOnsetSource>(),
                                      std::move(elastic_deps));
    install_consolidate_commands();
    // Render in place (plugins.graph.freeze, plugins.offline; ADR-0051): a
    // worker prints the track, this thread starts it and puts the file in the
    // document (follow_render()).
    registry_.install("track.freeze", ExplainingHandler([this](const CommandContext& ctx,
                                                               std::string& why) {
                          return start_render(model::RenderKind::Freeze, ctx.argument, why);
                      }));
    registry_.install("track.commit", ExplainingHandler([this](const CommandContext& ctx,
                                                               std::string& why) {
                          return start_render(model::RenderKind::Commit, ctx.argument, why);
                      }));
    registry_.install("track.process_selection",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          return start_render(model::RenderKind::Process, ctx.argument, why);
                      }));
    // A plug-in's own editor (ADR-0088): the slot's host is asked; the
    // outcome is a PluginEditor event.
    for (const char* id : {api::kCommandOpenPluginEditor, api::kCommandClosePluginEditor}) {
        const bool open = std::string(id) == api::kCommandOpenPluginEditor;
        registry_.install(id, ExplainingHandler([this, open](const CommandContext& ctx, std::string& why) {
                              if (!editors_) {
                                  why = "this engine is not hosting plug-ins, so no plug-in editor can open";
                                  return false;
                              }
                              const bool ok = open ? editors_->open(ctx.target, ctx.argument, why)
                                                   : editors_->close(ctx.target, ctx.argument, why);
                              post_editor_events();
                              return ok;
                          }));
    }
    registry_.install("track.render_cancel",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (elastic_ && elastic_->cancel()) return true;
                          if (render_waiting_) {
                              const model::Id track = render_waiting_->track;
                              render_waiting_.reset();
                              announce_render(api::RenderState::Cancelled, 0, track,
                                              "the render was cancelled; nothing was changed");
                              return true;
                          }
                          if (!render_) {
                              why = "no render is running";
                              return false;
                          }
                          render_->cancel();
                          return true;
                      }));
    registry_.install("track.unfreeze",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          api::RenderOptions o;
                          if (!api::parse_render_argument(ctx.argument, o, why)) return false;
                          if (render_ || render_waiting_) {
                              why = "a render is running; cancel it or wait for it";
                              return false;
                          }
                          if (takes_in_flight() || playback_busy() ||
                              session_.transport().state() != TransportState::Stopped) {
                              why = "stop the transport before unfreezing a track";
                              return false;
                          }
                          std::vector<model::ReplicationUpdate> updates;
                          if (!unfreeze_track(*document_, o.track, updates, why)) return false;
                          document_changed_by_engine(updates);
                          return true;
                      }));
    registry_.install("transport.varispeed",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          return apply_varispeed(session_, ctx.argument, why);
                      }));
    // Pro Tools' Loop Playback and Loop Record, Logic's Cycle: session
    // settings, saved and outside undo like the range (ADR-0016, updates
    // "the loop on switch", "loop record as a record mode" and "Logic's
    // cycle area").
    for (const char* id : {"transport.toggle_loop", "transport.toggle_loop_record",
                           "transport.toggle_cycle", "transport.cycle_selection"}) {
        registry_.install(
            id, ExplainingHandler([this, id = std::string(id)](const CommandContext& ctx,
                                                               std::string& why) {
                const model::SessionSettings& was = document_->current().settings;
                model::SetSettings op{was};
                if (!toggle_loop_mode(id, op.settings.transport, ctx.argument, why)) return false;
                if (session_.loop_take_running()) {
                    why = loop_take_refusal(was.transport, op.settings.transport);
                    if (!why.empty()) return false;
                }
                model::ReplicationUpdate u;
                if (!document_->apply(model::Operation{std::move(op)}, u, why)) return false;
                send_update(u);
                show_document(false);
                return true;
            }));
    }
    for (const char* id : {"transport.punch_selection", "transport.clear_punch",
                           "transport.set_pre_roll", "transport.set_post_roll",
                           "transport.toggle_input_only", "transport.toggle_pre_post_roll",
                           "transport.toggle_quick_punch"}) {
        registry_.install(
            id, ExplainingHandler([this, id = std::string(id)](const CommandContext& ctx,
                                                               std::string& why) {
                const model::SessionSettings& was = document_->current().settings;
                model::SetSettings op{was};
                if (!edit_transport_field(id, op.settings.transport, op.settings.sample_rate,
                                          ctx.argument, why)) {
                    return false;
                }
                if (take_open_or_requested()) {
                    why = take_punch_refusal(was.transport, op.settings.transport);
                    if (!why.empty()) return false;
                }
                model::ReplicationUpdate u;
                if (!document_->apply(model::Operation{std::move(op)}, u, why)) return false;
                send_update(u);
                show_document(false);
                return true;
            }));
    }
    // The click strip (ADR-0355): allowed under a take, as a fader move is.
    for (const char* id : {"click.set_level", "click.toggle_mute", "click.set_output"}) {
        registry_.install(
            id, ExplainingHandler([this, id = std::string(id)](const CommandContext& ctx,
                                                               std::string& why) {
                model::SetSettings op{document_->current().settings};
                if (!model::edit_click_strip(id, ctx.argument, model::kMaxOutputChannels,
                                             op.settings.click, why)) {
                    return false;
                }
                model::ReplicationUpdate u;
                if (!document_->apply(model::Operation{std::move(op)}, u, why)) return false;
                send_update(u);
                show_document(false);
                return true;
            }));
    }
    // Sample-level editing (ADR-0052): a copy of the region's span with the
    // stretch processed, written beside the take, never over it. On the
    // control thread: it reads and writes files, and the audio thread never
    // waits for it.
    registry_.install("sample.edit",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          if (take_open_or_requested()) {
                              why = "stop recording before editing samples; nothing was edited";
                              return false;
                          }
                          SampleEditRequest request;
                          if (!parse_sample_edit(ctx.argument, request, why)) return false;
                          std::vector<model::ReplicationUpdate> updates;
                          if (!sample_edit(*document_, session_, *session_.folder(), request,
                                           updates, why)) {
                              return false;
                          }
                          for (const auto& u : updates) send_update(u);
                          show_document(false);
                          return true;
                      }));
    install_latency_commands();
    install_audio_device_commands();
    install_audio_output_command();
    install_loop_preview_commands();
    install_mix_assist_commands();
    install_agent_commands();
    install_subset_render_command();
    install_plugin_file_commands();
    install_rate_commands();
    install_about_command();
    install_latency_report_command();
    install_unused_media_commands();
    install_ltc_sync();
    install_device_set();
    install_graph_commands();
    install_retry_command();
    install_stereo_commands();
    install_monitor_section_commands(registry_, session_);
    install_monitor_tap_commands(registry_, *monitor_follower_,
                                 [this]() { return document_->current(); });
    install_balance_commands(registry_, *balance_);
    for (const auto& spec : command_catalog()) {
        if (spec.domain == CommandDomain::Engine && registry_.implemented(spec.id)) {
            implemented_.push_back(spec.id);
        }
    }
    // The plan is published once the reader has its window, in the
    // control thread's first turns.
    show_document(true);
    publisher_->set_health(api::kHealthPluginsDisabled, true);
    show_inserts(true);
    // With no backend (tests), at once; otherwise once the period is known.
    start_hosting();
    // Standing, so the first interface to attach is offered them.
    offer_orphans();
    if (opts_.active_folder == nullptr) own_folder_ = std::make_unique<ActiveFolder>();
    folder_ = opts_.active_folder != nullptr ? opts_.active_folder : own_folder_.get();
    announce_folder();
    latency_source_ = opts_.latency_source;
    // Standing from the start, so the first interface sees "no audio device".
    announce_audio_devices();
    announce_latency();
}

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/engine_control_server.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

#include "sonora/active_folder.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/audio_device.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"
#include "sonora/plugin_telemetry.h"
#include "sonora/audio_backend.h"
#include "sonora/closed_take.h"
#include "sonora/consolidate.h"
#include "sonora/elastic/elastic_commands.h"
#include "sonora/elastic/library_stretcher.h"
#include "sonora/factory_preset_reader.h"
#include "sonora/ltc_sync_control.h"
#include "sonora/varispeed_command.h"
#include "sonora/frame_text.h"
#include "sonora/model/groups.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/playback_controller.h"
#include "sonora/plugin_block_list.h"
#include "sonora/plugin_editors.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"
#include "sonora/sample_edit.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_saver.h"

namespace sonora {

namespace {

uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

api::ModelUpdate to_wire(const model::ReplicationUpdate& u) {
    api::ModelUpdate m;
    switch (u.kind) {
        case model::ReplicationUpdate::Kind::Op: m.kind = api::ModelUpdateKind::Op; break;
        case model::ReplicationUpdate::Kind::Undo: m.kind = api::ModelUpdateKind::Undo; break;
        case model::ReplicationUpdate::Kind::Redo: m.kind = api::ModelUpdateKind::Redo; break;
        case model::ReplicationUpdate::Kind::Snapshot:
            m.kind = api::ModelUpdateKind::Snapshot;
            break;
        case model::ReplicationUpdate::Kind::SnapshotHeader:
            m.kind = api::ModelUpdateKind::SnapshotHeader;
            break;
        case model::ReplicationUpdate::Kind::SnapshotPart:
            m.kind = api::ModelUpdateKind::SnapshotPart;
            break;
    }
    m.part_count = u.part_count;
    m.part_bytes = u.part_bytes;
    m.revision = u.revision;
    m.undo_floor = u.undo_floor;
    m.next_id = u.next_id;
    m.bytes = u.bytes;
    m.label = u.label;
    return m;
}

// How long the control thread sleeps when nothing arrives: the period of
// the take-failure and fatal checks, as the terminal loop's frame was.
constexpr auto kIdle = std::chrono::milliseconds(50);
// While the controller waits on the disk reader (a plan, a locate, a roll
// or a take): a roll asked for starts within this of its window becoming
// resident.
constexpr auto kBusy = std::chrono::milliseconds(2);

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

// While nothing gave L, how often the server's own figure is read again.
constexpr uint64_t kReportedLatencyPeriodMs = 500;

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

// What a loop take refuses of a transport change, or "". The wraps keep to
// the A and B the take's files give, which recovery reads back (ADR-0016
// §1, §5); and a mode changed under the take would have every screen show
// one the take is not in.
std::string loop_take_refusal(const model::Transport& was, const model::Transport& now) {
    if (now.loop != was.loop) {
        return "the loop range cannot change while loop record runs (from " +
               frame_text(static_cast<uint64_t>(was.loop[0])) + " to " +
               frame_text(static_cast<uint64_t>(was.loop[1])) + "); stop ends the take";
    }
    if (now.loop_playback != was.loop_playback) {
        return "loop playback cannot change while loop record runs; stop ends the take";
    }
    if (now.loop_record != was.loop_record) {
        return "the record mode cannot change while loop record runs; stop ends the take";
    }
    return {};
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

// What a take refuses of the punch range, or "". The take copied it when it
// started and its files' Description names it, which recovery reads back; a
// change saved under it would leave the session saying a range the take did
// not use. The rolls are in no file, so a change waits for the next roll.
std::string take_punch_refusal(const model::Transport& was, const model::Transport& now) {
    if (now.quick_punch != was.quick_punch || now.rolls_on != was.rolls_on) {
        return "a take is recording; the record mode changes after Stop";
    }
    if (now.punch == was.punch) return {};
    return "a take is recording; the punch range changes after Stop";
}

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

// Notices replayed to a client that attaches later. A device notice comes
// first and matters most; a flood after it is not worth a restarted
// interface's screen.
constexpr std::size_t kMaxStandingNotices = 32;

static_assert(api::kInsertSlots == model::kInsertSlots,
              "the state block has a slot for every insert slot the model has");

// This engine hosts no plugin until engine/plugin_client lands (ADR-0012
// checklist 4). It says so rather than accept an insert it would play dry
// or silent with nothing on screen to say why: an operation that would
// start a host is NotImplemented, its catalog is empty, every insert a
// loaded session holds shows faulted, and the health flag is up.
const char* const kNoHosting =
    "plugin hosting is not in this engine yet (engine/plugin_client, ADR-0012 checklist 4)";

// ADR-0012, amendment of 2026-10-19, item 6: an insert a client adds names
// a plugin the catalog does not have yet, while the first scan of this run
// has not completed.
const char* const kScanRunning = "the plug-in scan is still running";

// Q3 (owner, 2026-10-19): never during a take.
const char* const kNoRescanWhileRecording =
    "not during a take: a plug-in scan runs plug-in code; stop the transport, then rescan";

// By index and by ordered key, not by a walk of the whole catalog: a
// compound of 256 inserts against thousands of plugins is one turn
// (rt-engineer on #95).
const api::PluginInfo* catalog_find(const PluginScanner::Catalog& c, model::PluginFormat format,
                                    const std::string& id) {
    return c.find_plugin(static_cast<api::PluginFormat>(format), id);
}

std::string host_id(const model::PluginRef& p) {
    return p.format == model::PluginFormat::Vst3 ? "vst3:" + p.id : p.id;
}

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

// What a chain could run on `channels`: as many in as out, the track's, or
// a mono plugin replicated (the host's rule, plugins/host chain.h).
bool fits(uint32_t in, uint32_t out, uint16_t channels) {
    return in == out && (in == channels || in == 1);
}

std::string fit_refusal(const std::string& name, uint32_t in, uint32_t out, uint16_t channels) {
    return name + " has " + std::to_string(in) + " in and " + std::to_string(out) + " out; the track has " +
           std::to_string(channels) + (channels == 1 ? " channel" : " channels");
}

uint64_t steady_ms_now() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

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
                                 // Positional: engine track i plays the
                                 // document's display track i.
                                 std::vector<std::size_t> peers;
                                 const model::Snapshot doc = document_->current();
                                 const auto& tracks = doc.edit->tracks;
                                 if (engine_track >= tracks.size()) return peers;
                                 for (const model::Id id : model::group_peers(
                                          *doc.edit, tracks[engine_track]->id, model::kGroupArm)) {
                                     for (std::size_t i = 0; i < tracks.size(); ++i) {
                                         if (tracks[i]->id == id) peers.push_back(i);
                                     }
                                 }
                                 return peers;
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
                          const model::Snapshot now = document_->current();
                          // ADR-0263: a source renders the solo copy of its stem.
                          StemsPlan plan;
                          if (!bounce_source_plan(now, o, plan, why)) return false;
                          if (!plan.stems.empty() && o.mode == api::BounceMode::RealTime) {
                              why = "a source other than the main mix renders offline; "
                                    "real time records the live main mix only";
                              return false;
                          }
                          if (o.each) return start_each_bounce(now, o, plan, why);
                          const model::Snapshot render = bounce_source_snapshot(now, plan);
                          if (!bounce_check(render, o, why)) return false;
                          bounce_said_ = 0;
                          if (!bounce_job_.start(session_, *playback_, render, *session_.folder(),
                                                 o, why)) {
                              return false;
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
    // Consolidate (ADR-0031 §6): the render runs on a worker, never the
    // audio thread; the edit is committed here, in tick().
    registry_.install("session.consolidate",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          api::ConsolidateArgument a;
                          if (!api::parse_consolidate_argument(ctx.argument, a, why)) return false;
                          if (consolidate_job_.active()) {
                              why = "a consolidate is already running; cancel it or wait for it";
                              return false;
                          }
                          if (takes_in_flight()) {
                              why = "stop recording before consolidating; nothing was consolidated";
                              return false;
                          }
                          ConsolidateRequest rq;
                          rq.track = a.track;
                          rq.playlist = a.playlist;
                          rq.start = a.start;
                          rq.end = a.end;
                          rq.name = a.name;
                          const model::Snapshot now = document_->current();
                          ConsolidateRequest resolved;
                          if (!consolidate_check(now, rq, resolved, why)) return false;
                          consolidate_dir_ = *session_.folder();
                          consolidate_track_ = a.track;
                          consolidate_said_ = 0;
                          consolidate_job_.start(now, consolidate_dir_, std::move(resolved));
                          announce_consolidate(api::kConsolidateRunning, 0, "");
                          return true;
                      }));
    registry_.install("session.consolidate_cancel",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (!consolidate_job_.active()) {
                              why = "no consolidate is running";
                              return false;
                          }
                          consolidate_job_.cancel();
                          return true;
                      }));
    // Render in place (plugins.graph.freeze, plugins.offline; ADR-0051): the
    // render rolls the live chain in real time, this thread starts it and
    // puts the file in the document (follow_render()).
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
                          if (render_) {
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
    install_loop_preview_commands();
    install_rate_commands();
    install_ltc_sync();
    install_graph_commands();
    install_stereo_commands();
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
    drop_reading_flushes();
    // Its worker reads the hosts that go next.
    render_.reset();
    release_editors("the plug-in hosts were stopped with the audio device");
    hosting_.reset();
    // The next activation builds hosting again, for its own period.
    hosting_tried_ = false;
    playback_->after_deactivate();
}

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

void EngineControlServer::send_update(const model::ReplicationUpdate& update) {
    std::string out;
    api::wire::encode(to_wire(update), out);
    send(out);
}

void EngineControlServer::show_document(bool mix_changed) {
    const model::Snapshot& doc = document_->current();
    if (mix_changed) apply_mix();
    std::string why;
    if (playback_->show(doc, why)) {
        if (hosting_) hosting_->built(playback_->last_built_epoch());
        // Once per change in the count, not per edit: the operator needs to
        // know MIDI is silent, not to be told so at every nudge.
        const uint32_t silent = playback_->last_report().silent_midi_tracks;
        if (silent != silent_midi_said_) {
            silent_midi_said_ = silent;
            if (silent > 0) {
                api::EngineEvent e;
                e.kind = api::EventKind::Notice;
                e.text = "playback: " + std::to_string(silent) +
                         (silent == 1 ? " MIDI or instrument track plays"
                                      : " MIDI or instrument tracks play") +
                         " nothing yet; this version edits and saves MIDI but does not play it";
                post_event(e);
            }
        }
    } else {
        // What plays does not change; the operator must know the edit is
        // not what is heard.
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "playback: the session as edited cannot be played: " + why;
        post_event(e);
    }
}

void EngineControlServer::warn_midi_budget() {
    const model::History& h = document_->history();
    const uint64_t max = h.midi_max_entries();
    const uint64_t now = h.current_midi_entries();
    // now >= 0.9 max, in integers.
    const bool high = now * 10 >= max * 9;
    if (high && !midi_warned_) {
        api::EngineEvent e;
        e.kind = api::EventKind::Notice;
        e.text = "MIDI holds " + std::to_string(now) + " of the " + std::to_string(max) +
                 " notes and events this engine allows (midi_max_entries): past it undo history"
                 " goes first, then edits and take placements are refused";
        post_event(e);
    }
    midi_warned_ = high;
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
    publish_plugin_counts(gather_plugin_counts(hosting_.get(), doc, session_.tracks().size()), *publisher_);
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
    reply(f.to, f.seq, failed.empty() ? DispatchResult::Ok : DispatchResult::Failed, message);
}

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
                 (d.param == model::AutomationParam::Volume ? "volume"
                  : d.param == model::AutomationParam::Pan  ? "pan"
                                                            : "volume trim") +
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
        t->set_touched(kAutoTrim, false);
        // The trim fader is the open session's, not a stored value.
        t->set_trim(1.0f);
    }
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
        case api::EventKind::LtcSync: ltc_event_ = bytes; break;
        // Not standing (ADR-0260): a client attaching later is sent none.
        case api::EventKind::LoopPreviewEnded: break;
    }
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

namespace {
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
    return true;
}
}  // namespace

bool EngineControlServer::load(ClientId from, const api::ModelRequest& m, std::string& why,
                               std::vector<std::string>& notices, bool& entered) {
    entered = false;
    std::string file;
    std::string_view bytes;
    if (!api::wire::decode_load(m.op, file, bytes, why)) return false;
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
    if (!next.load(bytes, session_.config().sample_rate, why, parts, api::wire::kMaxModelBytes)) {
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
    // What the autosave is named after and compared with; a folder or a new
    // session has no file until its first Save.
    session_file_ = opened_file;
    // A Load that stayed in the folder may have opened that very autosave:
    // from now on it is the operator's file, never discarded on leaving.
    folder_->set_untitled_autosave({});
    covered_revision_ = document_->current().revision;
    next_autosave_ms_ = steady_ms_now() + opts_.autosave_period_ms;
    autosave_soon_ = false;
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

void EngineControlServer::post_event(const api::EngineEvent& event) {
    std::string bytes;
    api::wire::encode(event, bytes);
    remember(event, bytes);
    send(bytes);
}

void EngineControlServer::post_transient(const api::EngineEvent& event) {
    std::string bytes;
    api::wire::encode(event, bytes);
    send(bytes);
}

void EngineControlServer::set_inputs_connected(uint32_t count, bool none_is_a_problem) {
    publisher_->set_inputs_connected(count);
    publisher_->set_health(api::kHealthNoInputs, count == 0 && none_is_a_problem);
}

void EngineControlServer::send_to(Client& client, const std::string& bytes) {
    if (!client.held.empty()) {
        if (client.overflowed) return;
        if (client.held_bytes + bytes.size() > opts_.max_held_bytes) {
            client.overflowed = overflowed_ = true;
            return;
        }
        Held h;
        h.bytes = bytes;
        client.held_bytes += bytes.size();
        client.held.push_back(std::move(h));
        return;
    }
    write_to(client, bytes);
}

void EngineControlServer::write_to(Client& client, const std::string& bytes) {
    if (!client.out) return;
    // Cannot fail for what the server sends: a Snapshot is trimmed to
    // kMaxModelBytes, under kMaxMessageBytes.
    std::vector<std::string> frames;
    std::string error;
    if (!api::wire::split_frames(bytes, frames, error)) return;
    for (std::string& f : frames) client.out(std::make_shared<const std::string>(std::move(f)));
}

void EngineControlServer::send_frames(Client& client, const std::vector<Frame>& frames) {
    if (!client.held.empty()) {
        if (client.overflowed) return;
        std::size_t size = 0;
        for (const Frame& f : frames) size += f->size();
        if (client.held_bytes + size > opts_.max_held_bytes) {
            client.overflowed = overflowed_ = true;
            return;
        }
        Held h;
        h.frames = frames;
        client.held_bytes += size;
        client.held.push_back(std::move(h));
        return;
    }
    write_frames(client, frames);
}

void EngineControlServer::write_frames(Client& client, const std::vector<Frame>& frames) {
    if (!client.out) return;
    for (const Frame& f : frames) client.out(f);
}

void EngineControlServer::send_to(ClientId id, const std::string& bytes) {
    const auto it = clients_.find(id);
    if (it != clients_.end()) send_to(it->second, bytes);
}

void EngineControlServer::send(const std::string& bytes) {
    for (auto& [id, client] : clients_) send_to(client, bytes);
}

void EngineControlServer::greet(ClientId id) {
    Client& client = clients_[id];
    api::Hello hello;
    hello.protocol_version = opts_.protocol_version;
    hello.state_layout_version = opts_.state_layout_version;
    hello.sample_rate = session_.config().sample_rate;
    hello.buffer_frames = audio_ != nullptr ? audio_->buffer_frames() : 0;
    hello.track_count = static_cast<uint32_t>(session_.tracks().size());
    for (const auto& t : session_.tracks()) hello.track_names.push_back(t->name());
    hello.implemented_commands = implemented_;
    // The capture channels the engine started with; track_count is the
    // capacity (ADR-0271).
    hello.input_count = static_cast<uint32_t>(session_.config().document_tracks());
    hello.output_count = opts_.output_count;
    hello.output_names = opts_.output_names;
    hello.output_names.resize(opts_.output_count);
    // session_commands' transport.play reads the range; a server wired
    // without it must not claim it.
    if (std::find(implemented_.begin(), implemented_.end(), "transport.play") !=
        implemented_.end()) {
        hello.capabilities.push_back(api::kCapabilityPlayRange);
    }
    hello.capabilities.push_back(api::kCapabilityBounce);
    hello.capabilities.push_back(api::kCapabilityRender);
    hello.capabilities.push_back(api::kCapabilityRenderInsert);
    hello.capabilities.push_back(api::kCapabilityStems);
    hello.capabilities.push_back(api::kCapabilityPluginEditor);
    hello.capabilities.push_back(api::kCapabilityPluginGraphs);
    hello.capabilities.push_back(api::kCapabilityBounceSource);
    hello.capabilities.push_back(api::kCapabilityStereoCombine);
    if (opts_.devices != nullptr) hello.capabilities.push_back(api::kCapabilityAudioDevice);
    if (opts_.switch_rate) hello.capabilities.push_back(api::kCapabilityEngineRate);
    if (elastic_) hello.capabilities.push_back(api::kCapabilityElastic);
    if (loop_preview_) hello.capabilities.push_back(api::kCapabilityLoopPreview);
    std::string bytes;
    api::wire::encode(hello, bytes);
    send_to(client, bytes);

    // A replica starts from the whole document and its undo window, so a
    // reconnecting interface undoes and redoes in step with the engine.
    send_snapshot({id});
    send_catalog(client);
    for (const std::string& e : notices_) send_to(client, e);
    for (const auto& [insert, e] : plugin_faults_) send_to(client, e);
    if (hosting_) {
        for (const auto& [insert, text] : hosting_->held_notices()) {
            api::EngineEvent e;
            e.kind = api::EventKind::Notice;
            e.text = text;
            std::string encoded;
            api::wire::encode(e, encoded);
            send_to(client, encoded);
        }
    }
    for (const std::string* e :
         {&session_folder_, &latency_, &inputs_missing_, &take_failed_, &fatal_,
          &recovery_offer_, &bounce_, &render_event_, &consolidate_, &audio_devices_,
          &ltc_event_}) {
        if (!e->empty()) send_to(client, *e);
    }
    send_settings_report(client);
    if (editors_) {
        for (const api::EngineEvent& e : editors_->standing()) {
            std::string encoded;
            api::wire::encode(e, encoded);
            send_to(client, encoded);
        }
    }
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
        if (live.count(id) == 0) telemetry_throttle_.forget(id);
    plugin_graphs_.forget_except(live);
    telemetry_live_ = std::move(live);
}

std::string EngineControlServer::transport_refusal(const model::Snapshot& doc,
                                                   model::MemberRef member) const {
    const auto* set = member.get_if<model::SetSettings>();
    if (set == nullptr || !take_open_or_requested()) return {};
    std::string why = take_punch_refusal(doc.settings.transport, set->settings.transport);
    if (!why.empty() || !session_.loop_take_running()) return why;
    return loop_take_refusal(doc.settings.transport, set->settings.transport);
}

std::string EngineControlServer::structure_lock(std::vector<bool>& pinned) const {
    pinned.clear();
    // A take about to start has its rows already (#162 review B2).
    if (playback_->record_requested()) return model::take_starting_track_refusal();
    // A closing take's files are placed on the document's tracks at their
    // engine rows once they are in (closed_take.cpp): every row stays, the
    // tracks that recorded it armed or not (#162 review B2).
    if (const int take = session_.closing_take()) return model::take_closing_track_refusal(take);
    if (session_.transport().state() != TransportState::Recording &&
        session_.recording_take() == 0) {
        return {};
    }
    // Arming is fixed for a take: the armed rows are the ones it records.
    const auto& tracks = session_.tracks();
    pinned.assign(tracks.size(), false);
    for (std::size_t i = 0; i < tracks.size(); ++i) pinned[i] = tracks[i]->rec_armed();
    return {};
}

std::string EngineControlServer::structure_refusal(const model::Snapshot& doc,
                                                   model::MemberRef member) const {
    std::vector<model::Id> after;
    if (!model::track_order_after(doc, member, after)) return {};
    const std::size_t engine_tracks = session_.tracks().size();
    if (after.size() > doc.edit->tracks.size() && after.size() > engine_tracks) {
        return "the engine was started with " + std::to_string(engine_tracks) +
               " tracks and the session has them all; delete a track before adding another";
    }
    std::vector<bool> pinned;
    if (std::string locked = structure_lock(pinned); !locked.empty()) return locked;
    return model::pinned_track_refusal(*doc.edit, after, pinned, "is recording", "stop recording");
}

std::string EngineControlServer::playlist_refusal(const model::EditState& now,
                                                  const std::vector<model::Id>& changed) const {
    if (changed.empty()) return {};
    if (playback_->record_requested()) return model::take_starting_playlist_refusal();
    // A closing take is placed on whatever playlist is active when its
    // files are in, on every track that recorded it, armed or not by then.
    if (const int take = session_.closing_take()) return model::take_closing_playlist_refusal(take);
    if (session_.transport().state() != TransportState::Recording &&
        session_.recording_take() == 0) {
        return {};
    }
    const auto& tracks = session_.tracks();
    std::vector<bool> pinned(tracks.size(), false);
    for (std::size_t i = 0; i < tracks.size(); ++i) pinned[i] = tracks[i]->rec_armed();
    return model::pinned_playlist_refusal(now, changed, pinned);
}

std::string EngineControlServer::step_refusal(bool undo) const {
    const model::History& h = document_->history();
    if (undo ? !h.can_undo() : !h.can_redo()) return {};
    const auto& target = h.step_edit(undo ? h.undo_depth() - 1 : h.undo_depth() + 1);
    const model::EditState& now = *document_->current().edit;
    if (std::string refused = playlist_refusal(now, model::active_playlist_changes(now, *target));
        !refused.empty()) {
        return refused;
    }
    const std::vector<model::Id> after = model::track_order(*target);
    if (after == model::track_order(now)) return {};
    std::vector<bool> pinned;
    if (std::string locked = structure_lock(pinned); !locked.empty()) return locked;
    return model::pinned_track_refusal(now, after, pinned, "is recording", "stop recording");
}

std::string EngineControlServer::catalog_refusal(const model::Snapshot& doc, model::MemberRef member) const {
    const model::PluginRef* ref = nullptr;
    const model::TrackEdit* on = nullptr;
    if (const auto* k = member.get_if<model::SetInsertKey>()) {
        // ADR-0058 §1: only a plug-in with a side-chain input takes a key.
        // One the catalog and this run's probes do not know is let through:
        // it is out of the chain anyway, and apply() judges the rest.
        if (k->key_bus == 0 || !scanner_) return {};
        for (const auto& t : doc.edit->tracks)
            for (const model::Insert& in : t->inserts)
                if (in.id == k->insert) ref = &in.plugin;
        if (ref == nullptr) return {};
        const auto& c = scanner_->catalog();
        uint32_t keys = 1;
        std::string name = ref->name;
        if (const api::PluginInfo* p = catalog_find(*c, ref->format, ref->id)) {
            keys = p->key_inputs;
            name = p->name;
        } else if (const plugin::probe::Record* rec = c->any_probe(host_id(*ref))) {
            keys = rec->sidechain_in;
        }
        if (keys != 0) return {};
        return std::string(model::insert_key_refusal::kNoKeyInput) + ": " + name +
               " cannot be keyed by a bus";
    }
    // A return's or the Master's chain is stereo, as its TrackEdit says
    // (ADR-0244).
    std::shared_ptr<const model::TrackEdit> strip;
    const auto strip_of = [&](model::Id id) {
        if (id == model::kMasterOutput) {
            strip = model::master_chain_track(*doc.edit);
            return;
        }
        for (const model::Bus& b : doc.edit->buses)
            if (b.id == id) strip = model::bus_chain_track(b);
    };
    if (const auto* a = member.get_if<model::AddInsert>()) {
        ref = &a->plugin;
        for (const auto& t : doc.edit->tracks)
            if (t->id == a->track) on = t.get();
        if (on == nullptr) strip_of(a->track);
    } else if (const auto* r = member.get_if<model::ReplaceInsert>()) {
        ref = &r->plugin;
        model::StripInsertAt at;
        if (model::find_strip_insert(*doc.edit, r->insert, at)) {
            if (at.kind == model::StripKind::Track) {
                on = doc.edit->tracks[at.strip].get();
            } else {
                strip_of(model::strip_op_id(*doc.edit, at));
            }
        }
    } else {
        return {};
    }
    if (on == nullptr) on = strip.get();
    // apply() names a track or insert that is not there.
    if (on == nullptr) return {};
    if (!scanner_) return kNoHosting;
    const auto& c = scanner_->catalog();
    if (!c->disabled.empty()) return c->disabled;
    if (const api::PluginInfo* p = catalog_find(*c, ref->format, ref->id)) {
        // The catalog's refusal words (§8).
        if (!p->usable) return p->name + " cannot be used: " + p->refusal;
        if (!fits(p->inputs, p->outputs, on->channels)) return fit_refusal(p->name, p->inputs, p->outputs, on->channels);
        return {};
    }
    // Not in the catalog sent: a probe this run finished for it (a chain
    // start, or the scan running) is as good.
    if (const plugin::probe::Record* rec = c->any_probe(host_id(*ref))) {
        const std::string name = rec->name.empty() ? ref->id : rec->name;
        if (!rec->ok()) return name + " cannot be used: " + rec->reason;
        if (!fits(rec->audio_in, rec->audio_out, on->channels))
            return fit_refusal(name, rec->audio_in, rec->audio_out, on->channels);
        return {};
    }
    if (!c->scanned) return kScanRunning;
    return "no plugin " + ref->id + " is installed";
}

// --- Snapshots off the document thread (ADR-0015 §4) ---------------------------

struct EngineControlServer::SnapshotJob {
    // The document's history as it was asked for; it shares every state with
    // the document, so the copy is a few hundred pointers. Freed once encoded.
    std::unique_ptr<model::History> history;
    uint64_t generation = 0;
    uint64_t revision = 0;
    // Clients whose `held` still has it to send; the control thread's alone.
    std::size_t holders = 0;
    // The worker's results, read by the control thread once `done` is seen.
    std::atomic<bool> done{false};
    bool ok = false;
    std::string error;
    uint64_t floor = 0;
    bool floor_followed = false;
    // Header, parts, window: each message's frames, shared by every client.
    std::vector<std::vector<EngineControlServer::Frame>> messages;
};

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

void EngineControlServer::start_threads() {
    // Something on the block before anyone reads it, so the first look at
    // the heartbeat is not "never published".
    publisher_->publish_once();
    publisher_->start();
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
    {
        std::lock_guard<std::mutex> lock(jobs_mutex_);
        jobs_stop_ = true;
        jobs_.clear();
    }
    jobs_wake_.notify_all();
    if (encoder_.joinable()) encoder_.join();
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

EngineControlServer::ClientId EngineControlServer::attach(Outbound out, Refuse refuse,
                                                          Queued queued) {
    Inbound in;
    in.kind = Inbound::Kind::Attach;
    in.out = std::move(out);
    in.refuse = std::move(refuse);
    in.queued = std::move(queued);
    ClientId id = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        id = next_client_++;
        in.client = id;
        if (stopping_ || !running()) return id;
        backlog_[id] = 0;
        inbound_.push_back(std::move(in));
    }
    wake_.notify();
    return id;
}

void EngineControlServer::detach(ClientId client) {
    Inbound in;
    in.kind = Inbound::Kind::Detach;
    in.client = client;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        backlog_.erase(client);
        if (stopping_ || !running()) return;
        inbound_.push_back(std::move(in));
    }
    wake_.notify();
    room_.notify_all();
}

void EngineControlServer::deliver(ClientId client, std::string frame) {
    Inbound in;
    in.kind = Inbound::Kind::Frame;
    in.client = client;
    const std::size_t n = frame.size();
    in.bytes = std::move(frame);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || !running()) return;
        const auto b = backlog_.find(client);
        if (b != backlog_.end()) {
            b->second += n;
            if (b->second > peak_backlog_.load(std::memory_order_relaxed)) {
                peak_backlog_.store(b->second, std::memory_order_release);
            }
        }
        inbound_.push_back(std::move(in));
    }
    wake_.notify();
}

EngineControlServer::Room EngineControlServer::wait_for_room(ClientId client, int timeout_ms) {
    std::unique_lock<std::mutex> lock(mutex_);
    const auto settled = [this, client]() {
        if (stopping_) return true;
        const auto b = backlog_.find(client);
        return b == backlog_.end() || b->second < opts_.max_client_backlog_bytes;
    };
    if (!room_.wait_for(lock, std::chrono::milliseconds(timeout_ms), settled)) return Room::Full;
    if (stopping_ || backlog_.find(client) == backlog_.end()) return Room::Gone;
    return Room::Ok;
}

void EngineControlServer::apply_mix() {
    playback_->apply_mix(document_->current());
    riders_.clear();
    send_riders_.clear();
}

void EngineControlServer::forget(ClientId id) {
    // A ride its client left before releasing (ADR-0009 §4 item 3): only
    // the tracks it was the last to ride, so a ride another client holds
    // stays where it is.
    for (auto it = riders_.begin(); it != riders_.end();) {
        if (it->second == id) {
            playback_->apply_gain(document_->current(), it->first);
            // Nor a touch it never released, which would hold the track off
            // its lanes for good.
            playback_->touch(document_->current(), it->first, kAutoVolume, false);
            playback_->touch(document_->current(), it->first, kAutoPan, false);
            playback_->touch(document_->current(), it->first, kAutoTrim, false);
            it = riders_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = send_riders_.begin(); it != send_riders_.end();) {
        if (it->second == id) {
            playback_->restore_ride(document_->current(), it->first);
            it = send_riders_.erase(it);
        } else {
            ++it;
        }
    }
    large_.erase(id);
    handled_.erase(id);
    loads_.erase(id);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        backlog_.erase(id);
    }
    room_.notify_all();
}

namespace {

// The length of the message a frame belongs to, from its header (wire.h).
std::size_t message_length(const std::string& frame) {
    if (frame.size() < api::wire::kFrameHeaderBytes) return 0;
    std::size_t v = 0;
    for (int i = 0; i < 4; ++i) {
        v |= static_cast<std::size_t>(static_cast<uint8_t>(frame[i])) << (8 * i);
    }
    return v;
}

}  // namespace

void EngineControlServer::frame(ClientId id, std::string bytes) {
    const auto it = clients_.find(id);
    if (it == clients_.end()) return;
    Client& c = it->second;
    const bool needs_slot = c.reassembler.idle() &&
                            message_length(bytes) > opts_.large_message_bytes &&
                            large_.size() >= opts_.max_large_in_flight;
    if (c.parked.empty() && !needs_slot) {
        feed(id, c, bytes);
        return;
    }
    // Behind its own parked frames too, so the client's order holds.
    if (c.parked.empty()) parked_.push_back(id);
    c.parked.push_back(std::move(bytes));
}

void EngineControlServer::feed(ClientId id, Client& c, const std::string& bytes) {
    handled_[id] += bytes.size();
    if (c.reassembler.idle() && message_length(bytes) > opts_.large_message_bytes) {
        large_.insert(id);
        if (large_.size() > peak_large_.load(std::memory_order_relaxed)) {
            peak_large_.store(large_.size(), std::memory_order_release);
        }
    }
    std::string message, error;
    // `c` may be gone once refuse() or handle() returns.
    switch (c.reassembler.add(bytes, message, error)) {
        case api::wire::Reassembler::Result::Partial: return;
        case api::wire::Reassembler::Result::Error:
            large_.erase(id);
            refuse(id, "a frame out of place: " + error);
            return;
        case api::wire::Reassembler::Result::Complete:
            large_.erase(id);
            handle(id, message);
            return;
    }
}

void EngineControlServer::unpark() {
    while (!parked_.empty() && large_.size() < opts_.max_large_in_flight) {
        const ClientId id = parked_.front();
        bool waits = false;
        for (;;) {
            const auto it = clients_.find(id);
            if (it == clients_.end() || it->second.parked.empty()) break;
            Client& c = it->second;
            if (c.reassembler.idle() &&
                message_length(c.parked.front()) > opts_.large_message_bytes &&
                large_.size() >= opts_.max_large_in_flight) {
                waits = true;
                break;
            }
            const std::string bytes = std::move(c.parked.front());
            c.parked.pop_front();
            feed(id, c, bytes);
        }
        if (waits) break;
        parked_.pop_front();
    }
}

void EngineControlServer::release_handled() {
    if (handled_.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [id, n] : handled_) {
            const auto b = backlog_.find(id);
            if (b != backlog_.end()) b->second -= std::min(n, b->second);
        }
    }
    handled_.clear();
    room_.notify_all();
}

void EngineControlServer::refuse(ClientId id, const std::string& why) {
    const auto it = clients_.find(id);
    if (it == clients_.end()) return;
    refused_.fetch_add(1, std::memory_order_acq_rel);
    // A client with no transport to close (InProcessEngine) loses the
    // message and stays; one on a socket is dropped, since a peer that
    // frames wrongly cannot be resynchronised.
    if (!it->second.refuse) return;
    const Refuse r = std::move(it->second.refuse);
    forget(id);
    clients_.erase(it);
    client_count_.store(clients_.size(), std::memory_order_release);
    r(why);
}

void EngineControlServer::take(Inbound& in) {
    switch (in.kind) {
        case Inbound::Kind::Attach: {
            Client& c = clients_[in.client];
            c.out = std::move(in.out);
            c.refuse = std::move(in.refuse);
            c.queued = std::move(in.queued);
            client_count_.store(clients_.size(), std::memory_order_release);
            greet(in.client);
            return;
        }
        case Inbound::Kind::Detach:
            forget(in.client);
            clients_.erase(in.client);
            client_count_.store(clients_.size(), std::memory_order_release);
            return;
        case Inbound::Kind::Frame: frame(in.client, std::move(in.bytes)); return;
    }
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
            period_ms = int((playback_busy() || sending_snapshot_ ? kBusy : kIdle).count());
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

void EngineControlServer::reply(ClientId to, uint64_t seq, DispatchResult result,
                                const std::string& message) {
    api::CommandReply r;
    r.seq = seq;
    r.result = result;
    r.message = message;
    std::string bytes;
    api::wire::encode(r, bytes);
    send_to(to, bytes);
}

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
        if (takes && session_.latency_probe().running()) {
            reply(from, r.seq, DispatchResult::Failed, kMeasuringRefusal);
            return;
        }
        // A Save As copy is not paced by checkpoints (exFAT has no hard
        // links, so it may copy every take), and the take would land in the
        // folder being left (#164 review). FakeEngine's start() says the same.
        if (takes && save_as_in_flight_) {
            reply(from, r.seq, DispatchResult::Failed, kSaveAsRefusal);
            return;
        }
        // Play from a session just opened waits for its plug-ins, at most
        // the bound (the owner's decision of 2026-10-18); a second press, a
        // stop or a take withdraws it. Record never waits: capture is
        // pre-insert.
        const bool would_play = !takes &&
                                (r.command == "transport.play" || r.command == "transport.toggle_play") &&
                                session_.transport().state() == TransportState::Stopped &&
                                !playback_->play_requested() && !playback_->record_requested();
        if (!held_plays_.empty()) {
            if (r.command == "transport.play") {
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
            if (r.command == "transport.stop" || starts_a_take(r.command)) release_plays(true);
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
        // SetSendMix or SetBusMix the release sends. Sends have no lanes
        // yet, so the gesture changes nothing more.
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
        const bool trim = c.param == api::ParamId::VolumeTrim;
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
            } else if (trim) {
                t.set_trim(c.value);
            } else {
                t.set_gain(c.value);
            }
        }
        // A touch holds the parameter off its lane in Touch, Latch and
        // Write until its release (ADR-0027 §3), even through a move: a
        // dropped release would hold it until the client leaves.
        const uint8_t param = pan ? kAutoPan : trim ? kAutoTrim : kAutoVolume;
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
        const std::vector<model::Id> order_before = track_order(document_->current());
        const std::vector<model::Id> sends_before = send_layout(document_->current());
        const model::MixState mix_before = document_->current().mix;
        const std::vector<model::Vca> vcas_before = document_->current().edit->vcas;
        switch (m.action) {
            case api::ModelAction::Apply: {
                model::Operation op;
                if (!model::decode_operation(m.op, op, why)) break;
                if (scanner_) as_scanned(op, *scanner_->catalog());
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
                if (!ok && no_host) refusal = DispatchResult::NotImplemented;
                break;
            }
            case api::ModelAction::Undo:
            case api::ModelAction::Redo: {
                const bool undo = m.action == api::ModelAction::Undo;
                why = step_refusal(undo);
                if (!why.empty()) break;
                ok = undo ? document_->undo(u, why) : document_->redo(u, why);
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
        }
        reply(from, m.seq, ok ? DispatchResult::Ok : refusal, ok ? "" : why);
        if (ok) {
            if (m.action == api::ModelAction::Load) {
                ++session_generation_;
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
                open_deadline_ms_ = steady_ms_now() + opts_.plugin_open_wait_ms;
                if (loop_preview_) loop_preview_->stop(api::LoopPreviewEnd::Closed);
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
                const bool render_was_running = render_ != nullptr;
                if (render_) {
                    const model::Id track = render_->request().track;
                    render_->cancel();
                    render_.reset();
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
            show_document(mix_changed);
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

void EngineControlServer::announce_bounce(api::BounceState state, uint32_t permille,
                                          uint64_t frames, const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Bounce;
    e.frame = permille;
    e.insert = frames;
    e.flags = static_cast<uint32_t>(state);
    e.text = text;
    post_event(e);
}

void EngineControlServer::announce_consolidate(uint32_t state, uint32_t permille,
                                               const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Consolidate;
    e.insert = consolidate_track_;
    e.frame = permille;
    e.flags = state;
    e.text = text;
    post_event(e);
}

bool EngineControlServer::start_each_bounce(const model::Snapshot& now,
                                            const api::BounceOptions& o, const StemsPlan& plan,
                                            std::string& why) {
    const auto folder = session_.folder();
    if (!folder) {
        why = "the session has no folder to bounce into yet; save it first";
        return false;
    }
    if (!stems_check_plan(now, *folder, o, plan, why)) return false;
    stems_job_.start(now, *folder, o, plan);
    announce_bounce(api::BounceState::Running, 0, 0, "");
    return true;
}

void EngineControlServer::follow_bounce() {
    if (!bounce_job_.active()) return;
    if (!bounce_job_.finished()) {
        // A step in a hundred: a long bounce is not a flood of events.
        const uint32_t p = bounce_job_.permille();
        if (p >= bounce_said_ + 10) {
            bounce_said_ = p;
            announce_bounce(api::BounceState::Running, p, 0, "");
        }
        return;
    }
    BounceJob::Result r = bounce_job_.collect();
    const std::string file = r.session_dir + "/" + r.bounced.relative_path;
    if (r.cancelled) {
        if (r.ok) std::remove(file.c_str());
        announce_bounce(api::BounceState::Cancelled, 0, 0,
                        "the bounce was cancelled; no file was kept");
        return;
    }
    if (!r.ok) {
        announce_bounce(api::BounceState::Failed, 0, 0, r.error);
        return;
    }
    // The session was saved as another folder while it rendered: the file is
    // in the old one, and the notice would name a path that is not here.
    if (*session_.folder() != r.session_dir) {
        std::remove(file.c_str());
        announce_bounce(api::BounceState::Failed, 0, 0,
                        "the session moved while bouncing; no file was kept");
        return;
    }
    announce_bounce(api::BounceState::Done, 1000, r.bounced.frames, r.bounced.relative_path);
}

void EngineControlServer::follow_consolidate() {
    if (!consolidate_job_.active()) return;
    if (!consolidate_job_.finished()) {
        // A step in a hundred: a long render is not a flood of events.
        const uint32_t p = consolidate_job_.permille();
        if (p >= consolidate_said_ + 10) {
            consolidate_said_ = p;
            announce_consolidate(api::kConsolidateRunning, p, "");
        }
        return;
    }
    ConsolidateJob::Result r = consolidate_job_.collect();
    const std::string file = r.session_dir + "/" + r.rendered.relative_path;
    if (r.cancelled) {
        if (r.ok) std::remove(file.c_str());
        announce_consolidate(api::kConsolidateCancelled, 0,
                             "consolidate was cancelled; nothing was changed");
        return;
    }
    if (!r.ok) {
        announce_consolidate(api::kConsolidateFailed, 0, r.error);
        return;
    }
    // Another session was opened, or this one moved, while it rendered: the
    // file belongs to a folder the document no longer names.
    if (*session_.folder() != r.session_dir) {
        std::remove(file.c_str());
        announce_consolidate(api::kConsolidateFailed, 0,
                             "the session was closed while consolidating; nothing was changed");
        return;
    }
    std::vector<model::ReplicationUpdate> updates;
    std::string why;
    if (!consolidate_commit(*document_, r.session_dir, r.request, r.rendered, updates, why)) {
        announce_consolidate(api::kConsolidateFailed, 0, why);
        return;
    }
    for (const auto& u : updates) send_update(u);
    show_document(false);
    announce_consolidate(api::kConsolidateDone, 1000, r.rendered.relative_path);
}

void EngineControlServer::announce_render(api::RenderState state, uint32_t permille,
                                          model::Id track, const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Render;
    e.frame = permille;
    e.insert = track;
    e.flags = static_cast<uint32_t>(state);
    e.text = text;
    post_event(e);
}

bool EngineControlServer::start_render(model::RenderKind kind, const std::string& argument,
                                       std::string& why) {
    // The command decides whether insert= is read (ADR-0087): Process
    // Selection only, so a freeze is never printed through part of a chain.
    const char* const command = kind == model::RenderKind::Process  ? api::kCommandProcessSelection
                                : kind == model::RenderKind::Commit ? "track.commit"
                                                                    : "track.freeze";
    api::RenderOptions o;
    if (!api::parse_render_argument(command, argument, o, why)) return false;
    if (render_ || bounce_job_.active() || stems_job_.exporting()) {
        why = "a render or a bounce is already running; cancel it or wait for it";
        return false;
    }
    if (takes_in_flight()) {
        why = "stop recording before rendering a track";
        return false;
    }
    if (session_.transport().state() != TransportState::Stopped || playback_busy()) {
        why = "stop the transport before rendering a track";
        return false;
    }
    const model::Snapshot now = document_->current();
    const RenderAsk ask = RenderAsk::from_options(o, now.settings.sample_rate);
    RenderRequest request;
    if (!plan_render(now, kind, ask, request, why)) return false;
    if (!hosting_ || !hosting_->ok()) {
        why = "plug-in hosting is not running, so the track's inserts cannot be printed";
        return false;
    }
    if (!hosting_->chain_ready(request.track)) {
        why = "the plug-in chain of this track is not running (it is still loading, restarting "
              "or down), so it cannot be printed; wait for its plug-ins to load";
        return false;
    }
    PluginHosting* const hosting = hosting_.get();
    const model::Id track = request.track;
    auto job = std::make_unique<RenderInPlace>(session_, *playback_);
    // hosting_ outlives render_: every path that resets it resets render_ first.
    job->set_solo(hosting);
    if (!job->start(now, *session_.folder(), request,
                    [hosting, track] { return hosting->chain_misses(track); }, why)) {
        return false;
    }
    render_ = std::move(job);
    render_said_ = 0;
    announce_render(api::RenderState::Running, 0, track, "");
    return true;
}

void EngineControlServer::document_changed_by_engine(
    const std::vector<model::ReplicationUpdate>& updates) {
    for (const model::ReplicationUpdate& u : updates) send_update(u);
    // As for a client's edit: the chains follow the document, then the plan
    // is built from it.
    if (hosting_) hosting_->show(document_->current(), false);
    show_document(false);
    show_inserts(false);
}

void EngineControlServer::follow_render() {
    if (!render_) return;
    const model::Id track = render_->request().track;
    RenderResult result;
    std::string error;
    bool cancelled = false;
    if (!render_->poll(result, error, cancelled)) {
        // A step in a hundred: a long render is not a flood of events.
        const uint32_t p = static_cast<uint32_t>(render_->progress() * 1000.0);
        if (p >= render_said_ + 10) {
            render_said_ = p;
            announce_render(api::RenderState::Running, p, track, "");
        }
        return;
    }
    const RenderRequest request = render_->request();
    const RenderBasis basis = render_->basis();
    render_.reset();
    const std::string file = *session_.folder() + "/" + result.relative_path;
    if (cancelled) {
        std::remove(file.c_str());
        announce_render(api::RenderState::Cancelled, 0, track,
                        "the render was cancelled; nothing was changed");
        return;
    }
    if (!error.empty()) {
        announce_render(api::RenderState::Failed, 0, track, error);
        return;
    }
    // A take that started meanwhile owns the playlists (structure_lock).
    if (takes_in_flight()) {
        std::remove(file.c_str());
        announce_render(api::RenderState::Failed, 0, track,
                        "a take started while the track rendered; nothing was changed");
        return;
    }
    std::vector<model::ReplicationUpdate> updates;
    if (!place_render(*document_, *session_.folder(), request, basis, result, updates, error)) {
        announce_render(api::RenderState::Failed, 0, track, error);
        return;
    }
    document_changed_by_engine(updates);
    announce_render(api::RenderState::Done, 1000, track, result.label);
}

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
        PluginHosting::PollResult r =
            hosting_->poll(steady_ms_now(), document_->current(), playback_->oldest_live_epoch());
        if (!r.ops.empty()) {
            apply_hosting_ops(r.ops);
            hosting_->show(document_->current(), false);
        }
        if (r.replan || !r.ops.empty()) show_document(false);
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
        forward_telemetry();
        post_editor_events();
    }
    follow_flushes();
    // Every plug-in of the session just opened has loaded or failed, or the
    // bound has passed: the play that waited goes now.
    if (!held_plays_.empty() && !plugins_loading()) release_plays(false);

    // The backend stopped calling the session. Said once; the interface
    // says why and leaves, and the wiring layer closes the take.
    if (audio_ != nullptr && !fatal_said_ && audio_->fatal()) {
        fatal_said_ = true;
        api::EngineEvent e;
        e.kind = api::EventKind::Fatal;
        e.text = audio_->fatal_reason();
        post_event(e);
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
        }
    }
}

}  // namespace sonora

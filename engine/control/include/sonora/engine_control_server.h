// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's side of the control API (ADR-0007 §4.1): where engine/core
// and contracts/api meet, and nowhere else.
//
// It owns the state block's writer and its publisher, the command handlers
// (install_session_commands), and the session document (ADR-0009 §2), and
// runs a control thread that takes requests as encoded bytes, handles them
// in order and answers as encoded bytes. It knows no transport: each client
// is an Outbound callback, attached with attach() and fed with deliver().
// In process that is InProcessEngine's queue; across processes it is
// ControlSocketServer (M7), one client per connection, and the state block
// lives in the memory Options::state_memory names (a memfd).
//
// Any number of clients. A reply goes to the client that asked; events and
// model updates go to every client. A client that attaches late gets Hello,
// the document's snapshot (the undo window included), and the events that
// still stand: notices, missing inputs, a failed take, a fatal backend. A
// client that frames or encodes wrongly is refused and detached, and nothing
// it sent reaches the session.
//
// Snapshots (ADR-0015 §4) are encoded off the document thread: the control
// thread copies the history, which shares every state, and a worker encodes
// the copy into a header, the chunk table's parts and the window. Whatever
// else is sent to that client meanwhile waits behind it, in order, so a
// replica sees nothing between its Snapshot's header and window. The parts
// go out as the client's transport drains them (Queued), at most two parts
// ahead, so a slow interface delays its own attach and nobody else's. One
// encoded Snapshot is held until every client it is for has been sent it;
// clients asking at one revision share it, and a client asking again while
// one it has not begun still waits is answered by that one, since what
// waits behind it brings the replica to now. What waits behind a Snapshot
// is bounded per client (Options::max_held_bytes): past it the client is
// not reading and is refused, as the socket drops one it cannot queue for.
//
// Playback (ADR-0009, update "playback on the M4/M7 control server"): the
// control thread is the document thread. It owns the PlaybackController,
// shows it the document after every change, adds each closed take to the
// document and sends the replicas the operations, and pumps the controller
// every turn of its loop, every 2 ms while something waits on residency.
// A take asked for by transport.record or transport.toggle_record is
// answered only once the gate resolves: Ok when it has started, Failed with
// the reason when it was refused, Failed "cancelled" when it was withdrawn.
//
// File > Save (ModelAction::Save, ADR-0015 update of 2026-10-25) is the
// saver thread's (session_saver.h): the control thread hands it the bytes
// and the document as it is, and answers the client when the save is done,
// in order with whatever else that client is sent. While a take is open
// every client is told "Saving after the next checkpoint".
//
// The session folder (ADR-0018 §2, §4): a Load that names its session file
// enters that file's folder (ActiveFolder::enter()) before the new document
// takes over, and is refused while a take is open or closing. One
// SessionFolder event stands, replaced at every folder change.
//
// Nothing here runs on the audio thread. The handlers reach it only
// through the atomics Track and Transport already have, the plan exchange
// and the session's command ring; the publisher reads those atomics on its
// own thread.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "sonora/agent_session.h"
#include "sonora/api/messages.h"
#include "sonora/api/missing_media.h"
#include "sonora/api/plugin_files.h"
#include "sonora/api/render.h"
#include "sonora/api/state_block.h"
#include "sonora/api/telemetry_throttle.h"
#include "sonora/api/wire.h"
#include "sonora/automation_write.h"
#include "sonora/automation_writer.h"
#include "sonora/bounce_job.h"
#include "sonora/bounce_source.h"
#include "sonora/command.h"
#include "sonora/loop_preview_service.h"
#include "sonora/render_in_place.h"
#include "sonora/consolidate_job.h"
#include "sonora/curve_repeat.h"
#include "sonora/dropout_log.h"
#include "sonora/machine_latency.h"
#include "sonora/model/operations.h"
#include "sonora/model/preset_step.h"
#include "sonora/model/stereo_combine.h"
#include "sonora/orphan_offer.h"
#include "sonora/platform/wait_set.h"
#include "sonora/late_plugins.h"
#include "sonora/plugin_graphs.h"
#include "sonora/plugin_hosting.h"
#include "sonora/session_commands.h"
#include "sonora/session_saver.h"
#include "sonora/state_publisher.h"
#include "sonora/stems_job.h"

namespace sonora {

class ActiveFolder;
class AudioDeviceSwitch;
class BalanceService;
class FactoryPresetReader;
class LtcSyncControl;
class MixAnalysisRunner;
class MixAssistService;
struct MixAssistReceipt;
class MonitorTapFollower;
class DeviceSetControl;
class DeviceSetHost;
class PlaybackController;
struct PlanReport;
class PluginEditors;
class PluginHosting;
class PluginScanner;
class SessionSaver;
class UnusedMediaService;
class Session;
namespace api {
struct AudioDeviceReport;
}
namespace backend {
class AudioBackend;
}
namespace elastic {
class ElasticService;
}
namespace sync {
class LtcChannelTap;
}
namespace model {
class Document;
class LoadParts;
struct ReplicationUpdate;
struct Snapshot;
}

class EngineControlServer {
public:
    // One frame (api/wire.h), immutable and shared: the catalog's frames
    // are split once by the scan worker and handed to every client as they
    // are, never copied per client.
    using Frame = std::shared_ptr<const std::string>;
    using Outbound = std::function<void(Frame frame)>;
    // Called on the control thread when a client is dropped for what it
    // sent; the transport then closes the connection. `why` names the fault.
    using Refuse = std::function<void(const std::string& why)>;
    // Bytes the client's transport has taken and not yet written, asked on
    // the control thread; empty for a transport with no limit (in process).
    using Queued = std::function<std::size_t()>;
    using ClientId = uint64_t;

    struct Options {
        // 100 Hz: inside the 100 Hz - 1 kHz the measurement found clean,
        // and the meters' ballistics need no more.
        uint64_t publish_period_ns = 10'000'000;
        // Told every tick what is being opened, for the dropout log.
        SessionActivity* activity = nullptr;
        // Asked before every take (session_commands.h).
        MayRecord may_record;
        // What the wiring layer keeps an eye on (inputs, the device
        // fallback), run on the control thread every housekeeping period.
        // It may call post_event() and the input setters.
        std::function<void(EngineControlServer&)> housekeeping;
        uint64_t housekeeping_period_ns = 1'000'000'000;
        // What Hello announces. Only the conformance suite changes these,
        // to check that a client refuses a mismatch.
        uint32_t protocol_version = api::kProtocolVersion;
        uint32_t state_layout_version = api::kStateLayoutVersion;
        // Where the state block lives: at least api::state_block_bytes() for
        // the session's tracks, 64-byte aligned, outliving the server. Null:
        // anonymous memory of the server's own.
        void* state_memory = nullptr;
        std::size_t state_memory_bytes = 0;
        // What one client may have delivered and not yet handled. Past it,
        // wait_for_room() holds that client's reader back, so a client that
        // floods is stopped at its own socket and costs bounded memory.
        std::size_t max_client_backlog_bytes = std::size_t{1} << 20;
        // A message over `large_message_bytes` (a Load, mostly) is held
        // whole while it is reassembled. At most this many are reassembled
        // at once; another client's large message waits, frames and all,
        // until one completes, and its reader waits with it.
        std::size_t large_message_bytes = std::size_t{1} << 20;
        std::size_t max_large_in_flight = 2;
        // The document the server starts from (what --place put on the
        // timeline). Null: engine_document(session), empty tracks.
        std::shared_ptr<const model::Snapshot> initial_document;
        // The consolidate job's render (tests make it fail or wait); null:
        // render_range().
        ConsolidateJob::RenderFn consolidate_render;
        // False: an armed track sends nothing to the monitor bus, whatever
        // its mode in the document (--no-input-monitoring).
        bool input_monitoring = true;
        // Plugin hosting (ADR-0012 checklist 5). Empty: none, and every
        // insert shows faulted (§5.5). Otherwise the server builds
        // PluginHosting once the backend's period is known (item 4 of the
        // amendment of 2026-10-14), or at once with `plugin_block_frames`
        // when there is no backend (tests).
        std::string plugin_host;
        std::vector<std::string> plugin_bundles;
        uint32_t plugin_block_frames = 0;
        // The plugin catalog's cache file (ADR-0012, amendment of
        // 2026-10-19, item 4 and change A: resolved by the entry layer).
        // Empty: the catalog lives in memory for the run.
        std::string plugin_cache;
        // The operator's plug-in block list (plugin_block_list.h), resolved
        // by the entry layer. Empty: kept in memory for the run.
        std::string plugin_block_list;
        // The image build id, in the cache header (change B).
        std::string plugin_build_id;
        // Windows plug-ins (ADR-0017 Y4), resolved by the entry layer: the
        // Wine prefix and the command that creates it before the first
        // scan of a bridged bundle (PluginScannerConfig). Empty: no step.
        std::string plugin_wine_prefix;
        std::vector<std::string> plugin_wine_prefix_command;
        std::vector<std::string> plugin_wine_server_wait_command;
        // Q1: a scan at every engine start. Off only in tests of the chains.
        bool plugin_scan_at_start = true;
        // Probe slots, one of them reserved for chain starts (change E); 0
        // is half the hardware threads, at least 2.
        uint32_t plugin_probe_slots = 0;
        // How long play from a freshly opened session waits for its
        // plug-ins (the owner's decision of 2026-10-18; §5.3's Ready bound).
        // Record never waits.
        uint64_t plugin_open_wait_ms = 10000;
        // MIDI's budget (ADR-0015 §5, owner decision O3): notes, events and
        // SysEx messages in the document, undo history's own included. Over
        // it undo history goes first; a session over it is refused at open,
        // and an edit still over it once history is gone is refused. A
        // Notice warns from 90 %. An engine setting, not a session key, so
        // a session over it is opened by raising this. 2^24, as
        // model::History::kDefaultMidiMaxEntries, which this header does
        // not see.
        uint64_t midi_max_entries = uint64_t{1} << 24;
        // What may wait for one client behind its Snapshot, the Snapshot
        // itself apart: ControlSocketServer's max_queued_bytes, which the
        // pacing would otherwise get round.
        std::size_t max_held_bytes = api::wire::kMaxMessageBytes + (std::size_t{16} << 20);
        // The folder the session was entered with (engine/app's, holding the
        // folder lock), outliving the server; a Load that names its file
        // enters that file's folder through it. Null: the server keeps one
        // of its own, which holds no lock until the first such Load (tests).
        ActiveFolder* active_folder = nullptr;
        // Where a new session's folder is made (engine/app's --sessions,
        // ADR-0018 §3): a Load with an empty path enters a fresh Untitled
        // folder there. Empty: such a Load keeps the active folder, as a
        // --dir run and the tests have it.
        std::string sessions_root;
        // The Preferences record folder (ADR-0204 amendment of 2026-11-15):
        // when set, a new session's Untitled folder is made there instead of
        // in sessions_root. A taken EngineSettingsSet replaces it.
        std::string record_folder;
        // The saver's folder sync (SessionFolder::SyncDirectory), for the
        // tests; null: the platform's.
        bool (*save_sync_directory)(const std::string& path) = nullptr;
        // The autosave (session-format.md, "Autosave"; ADR-0018 update of
        // 2026-10-27): the engine writes its own document to "Session File
        // Backups/<name>.autosave.sonora" this long after the last save or
        // autosave while there are edits, and soon after each take lands.
        // Only once the session has a file (a Load or a Save named one). 0:
        // never, as the tests and --dir runs have it; engine/app's
        // --autosave-seconds sets it, 60 by default.
        uint64_t autosave_period_ms = 0;
        // A last autosave of uncovered edits as the server stops (ADR-0303,
        // plan ui.autosave_restore 1.4); a test turns it off to stand for a
        // killed process.
        bool final_autosave = true;
        // Rotated autosave copies kept (EngineSettings::autosave_keep).
        std::size_t autosave_keep = 5;
        // The rotated backups each save keeps (SessionFolder::set_backups);
        // engine/app's --backups.
        std::size_t backups = session_files::kDefaultBackups;
        // The round trip (ADR-0019, update of 2026-10-26): where the
        // session's input_latency() came from at start, which the standing
        // Latency event says (None: the server's figure is read again until
        // it gives one); the file a measured or manual L is kept in for the
        // next start, under `latency_key` (empty: kept nowhere). A run
        // started with --input-latency still keeps a later latency.set or
        // measurement; only the figure the flag gave is not written. The
        // outputs the backend was opened with, the probe's to choose from.
        api::LatencySource latency_source = api::LatencySource::None;
        std::string latency_file;
        LatencyKey latency_key;
        uint32_t latency_outputs = 2;
        // The outputs the backend was opened with (Hello::output_count).
        uint32_t output_count = 2;
        // The audio-thread LTC tap the backend's callback runs after the
        // session (ADR-0124 amendment of 2026-11-15), outliving the server.
        // Null: sync.ltc.set accepts only "off".
        sync::LtcChannelTap* ltc_tap = nullptr;
        // The device's name for each of them (Hello::output_names, ADR-0273);
        // short or empty: the rest are sent empty, shown as "Out N".
        std::vector<std::string> output_names;
        // The Preferences values (ADR-0204), outliving the server; engine/app
        // passes the file it read at start. Null: an EngineSettingsSet is
        // refused NotStored and Hello is followed by no report.
        api::EngineSettingsStore* settings = nullptr;
        // The audio device chosen from the interface (ADR-0248): engine/app's
        // SwitchableBackend, outliving the server. Null: audio.device.list and
        // .select are refused and Hello does not announce "audio.device".
        AudioDeviceSwitch* devices = nullptr;
        // Two or more interfaces at once (ADR-0289): engine/app's host,
        // outliving the server. Null: devices.* are not installed and Hello
        // does not announce "audio.device_set".
        DeviceSetHost* device_set = nullptr;
        // Told, on the control thread, the device id a select moved the
        // stream to, before it is stored as the Preferences device, so the
        // store counts it as running rather than pending a restart.
        std::function<void(const std::string& device)> device_switched;
        // Keeps the output device an audio.output.select moved to for the
        // next start ("" for the default); false, with `why`, when it could
        // not. Empty: the choice lasts for this run.
        std::function<bool(const std::string& device, std::string& why)> keep_output;
        // Asked, on the control thread, once the backend has stopped (fatal())
        // and the take, if any, is closed: true when the stopped stream was
        // set aside and the housekeeping will open one again, so the session
        // stays up with no device meanwhile. False, or empty: the loss is
        // announced as Fatal and the wiring layer leaves.
        std::function<bool()> audio_lost;
        // Seconds of stereo the loop preview's voice holds (ADR-0260; the
        // app passes api::kLoopPreviewMaxSeconds). 0: no voice, and
        // loop.preview.* and the "loop.preview" capability are absent.
        uint32_t loop_preview_seconds = 0;
        // engine.rate.switch (ADR-0270): engine/app's, on the control thread.
        // Moves the audio server to `rate` and has the engine leave to start
        // again at it, or refuses with `why` and changes nothing. The take
        // check is the server's, made before. Empty: the command is not
        // installed and Hello does not announce "engine.rate".
        std::function<bool(uint32_t rate, std::string& why)> switch_rate;
        // Combine to Stereo / Split to Mono (ADR-0279). Null: the model's
        // planner (model::ModelStereoPlanner).
        std::shared_ptr<const model::StereoPlanner> stereo_planner;
        // The mix agent's per-launch token and whether it grants the Full
        // profile (ADR-0341 section 1). No token: no agent.control.
        AgentGrant agent;
    };

    static constexpr ClientId kFirstClient = 1;

    // `audio` may be null: then there are no xrun counts, no fatal check,
    // and buffer_frames is 0. Sizes the state block for the session's
    // tracks, here and once.
    EngineControlServer(Session& session, backend::AudioBackend* audio, Options options);
    ~EngineControlServer();
    EngineControlServer(const EngineControlServer&) = delete;
    EngineControlServer& operator=(const EngineControlServer&) = delete;

    // Starts the publisher and the control thread, with no client.
    void start();
    // As start(), with `out` attached first as kFirstClient: its Hello,
    // snapshot and standing events have gone through `out` when this
    // returns. `out` is called on the control thread from then on.
    void start(Outbound out);
    // Joins both threads and drops every client. Idempotent. Requests
    // delivered afterwards are dropped: a stopped engine answers nothing.
    void stop();
    bool running() const { return running_.load(std::memory_order_acquire); }

    // A new client. Any thread; never waits. Its Hello, snapshot and
    // standing events go through `out`, on the control thread, before
    // anything else does. `refuse` may be empty.
    ClientId attach(Outbound out, Refuse refuse, Queued queued = {});

    // The hosting, or null before it is built. The control thread's alone
    // (housekeeping, tests that inject a host's message): nothing else may
    // call into it.
    PluginHosting* plugin_hosting() { return hosting_.get(); }
    // The client is gone; nothing more is sent to it. Any thread.
    void detach(ClientId client);
    // One frame of a client's request (api/wire.h). Any thread; never
    // waits for the request to be handled. Outbound gets frames too.
    void deliver(ClientId client, std::string frame);
    void deliver(std::string frame) { deliver(kFirstClient, std::move(frame)); }

    enum class Room { Ok, Full, Gone };
    // For a transport's reader, before it reads the client's next frame:
    // waits up to `timeout_ms` while that client's backlog is full. Gone:
    // the client was detached or refused, or the server stopped. Any thread
    // but the control thread, which never waits on a client.
    Room wait_for_room(ClientId client, int timeout_ms);

    const void* state_block() const { return block_; }
    std::size_t state_block_bytes() const { return block_bytes_; }
    // Whether the block is where it should be. False only when
    // Options::state_memory was too small or misaligned.
    bool state_ready() const { return state_ready_; }

    // Clients attached now, and clients refused for what they sent since
    // construction. For diagnostics and the tests.
    std::size_t clients() const { return client_count_.load(std::memory_order_acquire); }
    // The one reader of factory presets (ADR-0029 �5), null without a plug-in
    // host. Blocking: its caller is the scan worker's thread, never the
    // control thread; plugin.rescan clears what it remembers as Blocked.
    FactoryPresetReader* preset_reader() { return preset_reader_.get(); }
    uint64_t refused() const { return refused_.load(std::memory_order_acquire); }
    // The most one client has had delivered and not handled, and the most
    // large messages reassembled at once, since construction.
    std::size_t peak_backlog_bytes() const {
        return peak_backlog_.load(std::memory_order_acquire);
    }
    std::size_t peak_large_in_flight() const {
        return peak_large_.load(std::memory_order_acquire);
    }
    // Snapshots encoded on the worker since construction, and the longest
    // the control thread was held taking one's copy, in microseconds
    // (ADR-0015 Unverified 7).
    uint64_t snapshots_encoded() const { return snapshots_encoded_.load(std::memory_order_acquire); }
    // Snapshots asked for, one per client an attach, Resync or Load is for:
    // each has been answered, shared or queued by the time it is counted.
    uint64_t snapshots_asked() const { return snapshots_asked_.load(std::memory_order_acquire); }
    // Live automation writes dropped since construction because the track
    // their plan played had left the document by the drain: a track
    // removed while rolling (#262 review N1).
    uint64_t automation_writes_orphaned() const {
        return orphan_writes_.load(std::memory_order_acquire);
    }
    // Autosaves written (Options::autosave_period_ms), for the tests.
    uint64_t autosaves() const;
    uint64_t longest_snapshot_copy_us() const {
        return longest_copy_us_.load(std::memory_order_acquire);
    }

    // --- the control thread, housekeeping, or before start() ---
    void post_event(const api::EngineEvent& event);
    // An event for the clients attached now only: not kept, so a client
    // that attaches later is not sent it.
    void post_transient(const api::EngineEvent& event);
    void set_input_connected(uint32_t track, bool connected) {
        publisher_->set_input_connected(track, connected);
    }
    void set_inputs_connected(uint32_t count, bool none_is_a_problem);

    // Engine-domain commands with a handler, in catalog order.
    const std::vector<std::string>& implemented() const { return implemented_; }

    // After stop() and AudioBackend::deactivate() have both returned: frees
    // every retired plan (ADR-0009 §4.1: then, and only then).
    void after_deactivate();

private:
    struct SnapshotJob;
    // What waits to go to a client behind a Snapshot: the Snapshot itself,
    // a message, or a reply whose result is the Snapshot's (a Resync's).
    struct Held {
        std::shared_ptr<SnapshotJob> job;
        std::string bytes;
        std::vector<Frame> frames;
        uint64_t reply_to = 0;
    };
    struct Client {
        Outbound out;
        Refuse refuse;
        Queued queued;
        api::wire::Reassembler reassembler;
        // Frames held back behind a large message that has no slot yet.
        std::deque<std::string> parked;
        std::deque<Held> held;
        std::size_t job_sent = 0;   // messages of the first held job already out
        std::size_t held_bytes = 0;   // of the messages in `held`
        bool overflowed = false;
    };
    struct Inbound {
        enum class Kind { Attach, Frame, Detach };
        Kind kind = Kind::Frame;
        ClientId client = 0;
        std::string bytes;
        Outbound out;
        Refuse refuse;
        Queued queued;
    };
    // A Load in parts from one client (protocol 10).
    struct LoadInParts {
        std::unique_ptr<model::LoadParts> parts;
        std::string refused;
    };

    void start_threads();
    void run();
    void take(Inbound& in);
    // One frame into the client's reassembler, or parked behind the cap on
    // large messages.
    void frame(ClientId id, std::string bytes);
    void feed(ClientId id, Client& c, const std::string& bytes);
    // Parked clients get a slot as slots free up, oldest first.
    void unpark();
    // The client is gone: its backlog, and any ride it left unreleased.
    void forget(ClientId id);
    // Refuses each client that went past max_held_bytes.
    void drop_overflowed();
    // The document's mix onto the engine's tracks; every ride ends there.
    void apply_mix();
    // Handled frames' bytes leave their clients' backlogs.
    void release_handled();
    void greet(ClientId id);
    // `bytes` or `frames` to the client now, past anything held.
    void write_to(Client& client, const std::string& bytes);
    void write_frames(Client& client, const std::vector<Frame>& frames);
    void refuse(ClientId id, const std::string& why);
    void handle(ClientId from, const std::string& bytes);
    // EngineSettingsSet (engine_settings_commands.cpp): stored or refused
    // whole, the autosave interval and the backup count applied at once.
    void handle_settings(ClientId from, const std::string& bytes);
    void send_settings_report(Client& client);
    // Where a Load with an empty path makes the new session's folder.
    const std::string& new_session_root() const;
    // That folder, made: in the record folder only after
    // check_record_folder(), which never makes its missing parents.
    std::string make_new_session_folder(std::string& why);
    void tick();
    // To every client.
    void send(const std::string& bytes);
    void send_to(Client& client, const std::string& bytes);
    void send_to(ClientId id, const std::string& bytes);
    // Frames already split, shared as they are.
    void send_frames(Client& client, const std::vector<Frame>& frames);
    // A Snapshot of the document as it is now, for each of `to`, behind
    // whatever each is still waiting for. With `reply_seq`, the asker's
    // reply follows it, Ok or the reason it could not be encoded.
    void send_snapshot(const std::vector<ClientId>& to, uint64_t reply_seq = 0);
    // Each client's held messages out, as far as finished Snapshots and the
    // transports' room allow. True while a client has a Snapshot part-sent.
    bool pump_snapshots();
    // The Snapshot to send now: the last one made, while a client still
    // waits for it and the document is where it was taken, else a new one.
    std::shared_ptr<SnapshotJob> snapshot_job();
    void encode_loop();
    void encode(SnapshotJob& job);
    // `restored_at_ms`: CommandReply::restored_from_autosave_at (ADR-0303).
    void reply(ClientId to, uint64_t seq, DispatchResult result, const std::string& message,
               uint64_t restored_at_ms = 0);
    void remember(const api::EngineEvent& event, const std::string& bytes);
    void send_update(const model::ReplicationUpdate& update);
    // The document changed: its plan to the controller, and its mix to the
    // Track atomics only when `mix_changed` (see show()).
    void show_document(bool mix_changed);
    // The document's inserts to the state block, every one faulted until
    // this engine can host plugins, and one standing PluginFault per active
    // insert: said when it enters the chain, cleared when it leaves (removed,
    // inactive). With `new_session`, every standing fault is cleared first:
    // the ids are another session's.
    void show_inserts(bool new_session);
    // The same for every aux return's chain and the Master's (ADR-0244),
    // into the state block's bus rows (engine_control_strip_inserts.cpp).
    void publish_strip_inserts(const model::Snapshot& doc, const char* no_hosting,
                               std::set<uint64_t>& in_chain,
                               const std::function<void(uint64_t, const std::string&)>& say);
    // Each return's and the Master's chain latency from the playing plan.
    void publish_strip_latency(const PlanReport& report);
    // A Notice once the document's MIDI reaches 90 % of midi_max_entries
    // (ADR-0015 §5), so the operator learns of the budget before a take, not
    // after. Said again only after it has fallen below and risen again.
    void warn_midi_budget();
    bool midi_warned_ = false;
    // A FlushPluginState (ADR-0012 §8): which inserts, and whether they can
    // be flushed. False, with `why`, to be answered Failed at once. With
    // hosting the reply is held: the running plugins' states are read
    // (PluginHosting::request_states), written by the saver thread, then
    // named in the document, and only then answered (finish_flush).
    bool flush_plugin_state(ClientId from, const api::ModelRequest& m, std::string& why);
    struct PendingFlush {
        ClientId to = 0;
        uint64_t seq = 0;
        // session_generation_ when asked: a session opened meanwhile has
        // other inserts, possibly under the same ids, and gets nothing.
        uint64_t generation = 0;
        // hosting_'s flush id while its states are read; 0 once they are
        // in `flush`, at the saver.
        uint64_t reading = 0;
        PluginHosting::Flush flush;
        // Saved for a plugin.file.set (ADR-0345): its Ok carries the
        // insert's insert.info, not an empty message.
        model::Id file_insert = 0;
        // Saved for render_waiting_ (ADR-0051, amendment 1), which goes on
        // when it ends; no client is answered.
        bool for_render = false;
    };
    // By the server's own id, the saver job's: hosting_'s ids start again
    // with each activation.
    std::map<uint64_t, PendingFlush> flushes_;
    uint64_t next_flush_ = 1;
    // Hosting's finished reads, to the saver (or answered when there is
    // nothing to write).
    void follow_flushes();
    // Reads hosting_ was asked for, forgotten when it goes.
    void drop_reading_flushes();
    // The saver wrote a flush's states (`written`), or could not (`why`).
    void finish_flush(uint64_t id, bool written, const std::string& why);
    // Every take the disk thread has closed joins the document: at a stop,
    // a punch-out, or a take started over another.
    void follow_transport();
    // Live automation writes (ADR-0027 §3): drained into the open pass
    // every turn; a pass whose roll has ended becomes one "Automation
    // Write" step, and its Write tracks fall back to Latch.
    void follow_automation();
    void finish_pass();
    // The pass's lanes as one "Automation Write" step; false, and a held
    // notice, when the document refuses it.
    bool apply_pass(std::vector<model::EditAutomation>& edits);
    // A Load: the open pass was written against the old document.
    void drop_pass();
    // Held record replies, once the controller no longer waits to start.
    void resolve_records();
    void pump_playback();
    bool playback_busy() const;

    Session& session_;
    backend::AudioBackend* audio_;
    Options opts_;

    api::StateBlockMemory own_block_;   // when Options::state_memory is null
    void* block_ = nullptr;
    std::size_t block_bytes_ = 0;
    bool state_ready_ = false;
    api::StateWriter writer_;
    std::unique_ptr<StatePublisher> publisher_;
    std::unique_ptr<model::Document> document_;
    // Built after document_ and destroyed before it; touched only by the
    // control thread, or before start() and after stop().
    std::unique_ptr<PlaybackController> playback_;
    // The loudness monitor tap's selection (ADR-0354): control thread only.
    std::unique_ptr<MonitorTapFollower> monitor_follower_;
    // The Reference view's live spectra (ADR-0419,
    // engine_control_server_balance.cpp): control thread only.
    std::unique_ptr<BalanceService> balance_;
    void follow_balance();
    // The plugin scan worker (ADR-0012, amendment of 2026-10-19, item 3):
    // for the life of the server, which is the engine process's, so a
    // reopen at another period does not rescan. Null when no host is
    // configured. Destroyed after hosting_, whose probes it answers.
    std::unique_ptr<PluginScanner> scanner_;
    std::unique_ptr<FactoryPresetReader> preset_reader_;
    // The catalog generation the clients were last sent.
    uint64_t catalog_sent_ = 0;
    // The catalog to clients, the scanner's notices said, once per turn.
    void follow_scanner();
    // ADR-0057: every running insert's latest telemetry, read from the
    // hosts' regions and sent to the clients at most kTelemetryMaxHz each.
    void forward_telemetry();
    api::TelemetryThrottle telemetry_throttle_;
    CurveRepeat curve_repeat_;
    std::vector<PluginHosting::TelemetryRead> telemetry_reads_;
    std::set<uint64_t> telemetry_live_;
    // ADR-0272: the watched inserts' spectra and every GR history.
    PluginGraphs plugin_graphs_;
    // The catalog a client is sent after the Snapshot.
    void send_catalog(Client& client);
    // Item 6: AddInsert and ReplaceInsert against the catalog. Empty when
    // the plugin may be inserted; the refusal otherwise.
    std::string catalog_refusal(const model::Snapshot& doc, model::MemberRef member) const;
    // A SetSettings that moves the loop range while a loop take records
    // (ADR-0016 §1), or the punch range while any take is open or
    // requested, by name; empty otherwise.
    std::string transport_refusal(const model::Snapshot& doc, model::MemberRef member) const;
    // ADR-0023 §5. Why no change of track order or set may go through now
    // (a take about to start, or one still closing), or empty with
    // `pinned` the rows a running take records (none when no take runs).
    std::string structure_lock(std::vector<bool>& pinned) const;
    // A member that adds a track past the engine's count, any that changes
    // the tracks while structure_lock() says so, or one that moves or
    // deletes a pinned row; empty otherwise.
    std::string structure_refusal(const model::Snapshot& doc, model::MemberRef member) const;
    // The same for the step an Undo (or a Redo) would restore.
    std::string step_refusal(bool undo) const;
    // ADR-0026 §4: a take goes onto its track's active playlist once its
    // files are in, so `changed` (tracks of `now` choosing another playlist)
    // may not include a recording track, nor any track while a take is about
    // to start or closing. Empty when they may.
    std::string playlist_refusal(const model::EditState& now,
                                 const std::vector<model::Id>& changed) const;
    // The plugin side, for one backend activation; null until the period is
    // known, and when no host is configured. Released in after_deactivate().
    std::unique_ptr<PluginHosting> hosting_;
    // The touch and refusal counts of the last turn, kept so a turn does not
    // allocate (the control thread's).
    std::vector<TrackPluginCounts> plugin_counts_;
    // Builds hosting_ when it can, once (the control thread).
    void start_hosting();
    // Its document operations (editor gestures) applied and sent.
    void apply_hosting_ops(std::vector<model::Operation>& ops);
    bool hosting_tried_ = false;
    // Plug-in editors (ADR-0088): built with hosting_ and released before
    // it. Its events go to every client each turn; the editors that stand
    // are sent to a client that attaches.
    std::unique_ptr<PluginEditors> editors_;
    void post_editor_events();
    // Every editor Closed with `why`, said, and the service released: the
    // hosts are about to go.
    void release_editors(const std::string& why);
    // Play from a freshly opened session, held until its plug-ins have
    // loaded or failed, or until open_deadline_ms_ (the owner's decision of
    // 2026-10-18). Record is never held.
    struct HeldPlay {
        ClientId to = 0;
        uint64_t seq = 0;
        std::string command;
        CommandContext ctx;
    };
    std::vector<HeldPlay> held_plays_;
    uint64_t open_deadline_ms_ = 0;
    bool plugins_loading() const;
    // Held plays dispatched (`cancelled`: answered Failed instead).
    void release_plays(bool cancelled);
    // The plans published when the state block last took the playing
    // plan's compensation.
    uint64_t compensation_shown_for_ = ~uint64_t{0};
    uint32_t silent_midi_said_ = 0;   // the MIDI tracks the last notice counted
    // Why the last plan could not be built, said once (ADR-0296); empty
    // once one is built.
    std::string unplayable_said_;

    CommandRegistry registry_;
    std::vector<std::string> implemented_;
    // The take install_session_commands numbers. The control thread's own;
    // the publisher sees it through set_take().
    int take_ = 1;
    bool quit_ = false;   // app.quit's flag; never set, as the engine never runs it
    // Pro Tools' record-ready, set and cleared by install_session_commands'
    // handlers; the publisher sees it through set_record_ready(), and a
    // session open clears it.
    bool record_ready_ = false;

    // The control thread's, or start()'s before that thread exists.
    std::map<ClientId, Client> clients_;
    // By engine track, the client whose ParameterChange last set its gain
    // since the document's faders were last applied: a rider that leaves
    // has that track's gain put back, and no other client's ride moves.
    std::map<uint32_t, ClientId> riders_;
    // The same by the model id of a send or aux bus ridden live (ADR-0022
    // update of 2026-10-31).
    std::map<model::Id, ClientId> send_riders_;
    // The pass being collected (0: none) and what it holds so far, reserved
    // when it opens; the drain buffer, sized once.
    uint64_t pass_open_ = 0;
    // The last plan epoch given out before the last Load: a pass begun on
    // it or an earlier plan is never written (AutomationWrite::epoch).
    uint64_t dropped_epoch_ = 0;
    PassWrites pass_writes_;
    std::vector<AutomationWrite> pass_drain_;
    // follow_automation()'s sorted document track ids, kept for capacity.
    std::vector<model::Id> drain_track_ids_;
    uint64_t write_overruns_said_ = 0;
    // Events that still stand, encoded, for a client that attaches later:
    // what a restarted interface must find on screen.
    std::vector<std::string> notices_;
    // One per insert with a fault standing, by insert id: kept apart from
    // notices_ so a cleared fault is never replayed and faults never crowd
    // a device notice out of kMaxStandingNotices.
    std::map<uint64_t, std::string> plugin_faults_;
    // The text of each standing fault, to say a change only once.
    std::map<uint64_t, std::string> fault_text_;
    std::string inputs_missing_;
    std::string take_failed_;
    std::string fatal_;
    std::string agent_state_;   // the last AgentState (ADR-0380 item 9)
    // The takes on disk the open session does not name (orphan_offer.h),
    // offered as one standing RecoveryOffer until placed or left. Found at
    // start and at every session open, never during a take (a Load is
    // refused then), so the take being written is never one of them.
    OrphanOffer orphans_;
    std::string recovery_offer_;
    // Options::active_folder, or one of the server's own when none was
    // given. Entered by a Load that names its file (ADR-0018 §2).
    std::unique_ptr<ActiveFolder> own_folder_;
    ActiveFolder* folder_ = nullptr;
    // The standing SessionFolder (ADR-0018 §4).
    std::string session_folder_;
    void announce_folder();
    // The round trip and the probe (ADR-0019, update of 2026-10-26): the
    // standing Latency event, what it says, and the measurement's cable
    // and pings said so far. The control thread's.
    std::string latency_;
    // Bounce Mix (ui.mixer.bounce): a worker or the audio thread's tap renders,
    // this thread starts it and says how it ended. The standing Bounce event,
    // and the last progress said.
    BounceJob bounce_job_;
    std::string bounce_;
    uint32_t bounce_said_ = 0;
    // Every block the plug-in hosts refused so far, tracks and strips: with
    // the late ones, a real-time bounce's dropout source (ADR-0306). Control
    // thread.
    uint64_t plugin_refused_total() const;
    // Every block a plug-in gave back late while rolling, read now.
    uint64_t plugin_late_total();
    // Each turn: counts them, and says after a roll which strips were late.
    void follow_late_plugins();
    LatePluginWatch late_plugins_;
    std::vector<LateChain> late_chains_;
    void announce_bounce(api::BounceState state, uint32_t permille, uint64_t frames,
                         const std::string& text);
    void follow_bounce();
    // How an offline bounce runs plug-in inserts (ADR-0305): the catalog of
    // now, the host binary and the live block; null while plug-in hosting
    // is not up, and an offline bounce with an insert is then refused.
    std::shared_ptr<const OfflineInsertsEnv> offline_inserts_env() const;
    // mix.bounce each=1: the stems job on a plan from bounce_source.h.
    bool start_each_bounce(const model::Snapshot& now, const api::BounceOptions& o,
                           const StemsPlan& plan, std::string& why);
    // Export Stems (ADR-0085): a worker renders, install_stems_commands()
    // starts it, follow_stems() says how it ended on the same Bounce event.
    // One export at a time: each side asks the other's gate.
    StemsJob stems_job_;
    BounceExportGate bounce_gate_{bounce_job_};
    // Render in place (ADR-0051): Freeze, Commit and Process Selection print
    // a track through its chain, offline in hosts of the render's own or, when
    // the chain cannot, on the live one (RenderInPlace), and this thread puts
    // the file in the document. The standing Render event and the last
    // progress said.
    std::unique_ptr<RenderInPlace> render_;
    // An offline render asked for while its live chain runs: the plug-ins'
    // states of now are saved into the document first, since the render's own
    // hosts read them from there.
    struct WaitingRender {
        model::RenderKind kind = model::RenderKind::Freeze;
        std::string argument;
        model::Id track = 0;
    };
    std::optional<WaitingRender> render_waiting_;
    std::string render_event_;
    uint32_t render_said_ = 0;
    void announce_render(api::RenderState state, uint32_t permille, model::Id track,
                         const std::string& text);
    bool start_render(model::RenderKind kind, const std::string& argument, std::string& why);
    bool read_render(model::RenderKind kind, const std::string& argument, RenderRequest& out,
                     std::string& why) const;
    bool start_live_render(const RenderRequest& request, std::string& why);
    bool start_offline_render(const RenderRequest& request,
                              std::shared_ptr<const OfflineInsertsEnv> env, std::string& why);
    // The waiting render's states are saved (`why` empty) or could not be.
    void render_states_saved(const std::string& why);
    void follow_render();
    // Elastic audio (ADR-0136): a worker stretches a region into a new file,
    // this thread places it, on the same Render event. Null when the build
    // has no stretcher: the command and its capability are then absent.
    std::unique_ptr<elastic::ElasticService> elastic_;
    // The compound the engine itself applied: every replica is sent it, the
    // chains follow the document and the playing plan is built again.
    void document_changed_by_engine(const std::vector<model::ReplicationUpdate>& updates);
    // The consolidate render (ADR-0031 §6): a worker renders, this thread
    // commits. The standing Consolidate event, the session folder it
    // renders into, and the last progress said.
    ConsolidateJob consolidate_job_;
    std::string consolidate_;
    std::string consolidate_dir_;
    uint64_t consolidate_track_ = 0;
    uint32_t consolidate_said_ = 0;
    void announce_consolidate(uint32_t state, uint32_t permille, const std::string& text);
    void follow_consolidate();
    void install_consolidate_commands();   // consolidate_commands.cpp
    api::LatencySource latency_source_ = api::LatencySource::None;
    api::LatencyStatus latency_status_ = api::LatencyStatus::Idle;
    std::string latency_text_;
    uint32_t measure_output_ = 0;
    uint32_t measure_input_ = 0;
    uint32_t measure_pings_ = 0;
    uint32_t pings_said_ = 0;
    void announce_latency();
    // The probe's progress and result, every turn.
    void follow_latency();
    // The backend's figure, while no source gave L.
    void follow_reported_latency();
    uint64_t next_reported_latency_ms_ = 0;
    // L takes are compensated by may not change: a take runs or is asked for.
    bool latency_fixed(std::string& why) const;
    // A measured or manual L kept for the next start, if a file is given.
    void keep_latency(uint32_t frames, api::LatencySource source);
    void install_latency_commands();
    // audio.device.list and .select (audio_device_commands.cpp, ADR-0248).
    void install_audio_device_commands();
    // loop.preview.start and .stop (loop_preview_commands.cpp, ADR-0260),
    // installed only with the voice, beside the capability.
    void install_loop_preview_commands();
    std::unique_ptr<LoopPreviewService> loop_preview_;
    // mix.plan.propose, mix.features, mix.plan.apply (mix_assist_commands.cpp,
    // ADR-0307): answered before the registry, whose Ok carries no message.
    void install_mix_assist_commands();
    bool take_mix_assist(ClientId from, const api::CommandRequest& r);
    // plugin.file.set and plugin.file.get (engine_control_server_plugin_files.cpp,
    // ADR-0345), installed with plug-in hosting: answered before the
    // registry, as their Ok carries insert.info. A set goes to the insert's
    // host as SetFile; once it loads the file, the insert's state is saved
    // the way FlushPluginState saves it, so the file is copied into the
    // session by hash, and only then is the set answered.
    void install_plugin_file_commands();
    bool take_plugin_files(ClientId from, const api::CommandRequest& r);
    // The SetFiles the hosts answered: a refusal is answered at once, a load
    // goes on to the state save.
    void follow_file_sets();
    // What `insert`'s slots hold now; false, with `why`, when no strip has
    // it or its plug-in declares no slot.
    bool plugin_insert_info(model::Id insert, api::InsertInfo& out, std::string& why) const;
    struct PendingFileSet {
        ClientId to = 0;
        uint64_t seq = 0;
        uint64_t generation = 0;
        model::Id insert = 0;
        std::string slot;
        std::string path;
    };
    std::map<uint32_t, PendingFileSet> file_sets_;  // by hosting_'s request id
    // (insert, slot) -> the path chosen this session, empty for the default.
    // A slot absent here shows the session's copy its insert's state names.
    // Cleared when a session opens.
    std::map<std::pair<model::Id, std::string>, std::string> file_paths_;
    // An Undo over the Mix Assistant's step also puts its values back, and
    // a Redo over it sets them again (ADR-0366). False: not ours.
    bool step_mix_assist(bool undo, model::ReplicationUpdate& u, bool& ok, std::string& why);
    const MixAssistReceipt* mix_assist_step(bool undo) const;
    // One History step, and with a plug-in preset's step the values it set
    // or replaced (ADR-0393, preset_step_commands.cpp).
    bool step_history(bool undo, model::ReplicationUpdate& u, std::string& why);
    model::PresetSteps preset_steps_;
    std::unique_ptr<MixAnalysisRunner> mix_analysis_;
    std::unique_ptr<MixAssistService> mix_assist_;
    // about.get (about_command.cpp, ADR-0343): answered before the
    // registry, whose Ok carries no message.
    void install_about_command();
    bool take_about(ClientId from, const api::CommandRequest& r);
    // latency.report (latency_report_command.cpp, protocol 129): a read of
    // the published state block, answered before the registry too.
    void install_latency_report_command();
    bool take_latency_report(ClientId from, const api::CommandRequest& r);
    // Remove Unused Audio and the session trash (ADR-0358,
    // engine_control_server_media.cpp), answered before the registry too.
    void install_unused_media_commands();
    bool take_unused_media(ClientId from, const api::CommandRequest& r);
    std::unique_ptr<UnusedMediaService> unused_media_;
    // The mix agent's session (agent_commands.cpp, ADR-0337/0338/0341).
    // Its edits and commands go through handle() as the pseudo client
    // kAgentClient, whose reply is captured into agent_reply_ instead of
    // sent, so they meet every check an interface's meet.
    void install_agent_commands();
    void install_subset_render_command();   // engine_control_server_subset_render.cpp
    bool take_agent(ClientId from, const api::CommandRequest& r);
    bool agent_handle(const std::string& request, std::string& message);
    bool agent_run(const std::string& id, const std::string& argument, int32_t target,
                   std::string& message);
    bool agent_arm(const std::string& id, int32_t target, std::string& message);
    bool agent_save(const std::string& id, const std::string& argument, std::string& message);
    bool agent_staged_ops(const api::AgentCommand& c, const model::Snapshot& staged,
                          AgentStagedOps& out, std::string& why);
    static constexpr ClientId kAgentClient = 0;
    struct AgentReply {
        bool active = false;
        bool got = false;
        DispatchResult result = DispatchResult::Ok;
        std::string message;
    } agent_reply_;
    std::unique_ptr<AgentHost> agent_link_;
    std::unique_ptr<AgentSession> agent_;
    // engine.rate.switch (rate_switch_commands.cpp, ADR-0270), when
    // Options::switch_rate is given.
    void install_rate_commands();
    // plugin.graph.watch and .unwatch (plugin_graph_commands.cpp, ADR-0272).
    void install_graph_commands();
    // plugin.retry (plugin_retry_command.cpp, ADR-0012 section 5.3).
    void install_retry_command();
    // track.combine_stereo and track.split_mono (stereo_commands.cpp,
    // ADR-0279): the planner's Compound applied as one undo step through
    // the same member checks as a client's edit; a refusal is a held Notice.
    void install_stereo_commands();
    bool run_stereo(bool combine, const std::string& argument, std::string& why);
    void stereo_notice(const std::string& text);
    bool select_audio_device(const std::string& device, std::string& why);
    // audio.output.select and the AudioOutput event (audio_output_commands.cpp,
    // ADR-0248 amendment of 2026-12-27).
    void install_audio_output_command();
    bool select_audio_output(const std::string& device, std::string& why);
    void announce_audio_output();
    void follow_audio_output();
    std::string audio_output_;        // the standing event
    std::string audio_output_text_;   // the last report announced, encoded
    // The backend stopped: closes the take and hands the stream to
    // Options::audio_lost, or announces Fatal (audio_loss.cpp).
    void follow_audio_loss();
    // The AudioDevices event, standing; `audio_devices_` keeps it for a
    // client that attaches later.
    void announce_audio_devices();
    void announce_audio_devices(const api::AudioDeviceReport& report);
    // Announces again when the device in use changed underneath (the
    // wiring layer's fallback, a device lost), and, while none is in use,
    // when the list or the reason changed; every housekeeping period.
    void follow_audio_device();
    std::string audio_devices_;
    std::string audio_device_announced_;
    // The last announcement's report, encoded, to tell a changed list.
    std::string audio_device_text_;
    // ModelAction::Load: refused (false, `why`) during a take, for a path
    // that is no session file, or a folder that cannot be entered; the old
    // session, document and folder then stay. `notices` are the entry's.
    // The path names a session file, or a folder without one (an unsaved
    // recording, entered Untitled), or nothing (a new session: a fresh
    // Untitled folder under Options::sessions_root, ADR-0018 §3).
    bool load(ClientId from, const api::ModelRequest& m, std::string& why,
              std::vector<std::string>& notices, bool& entered);
    // Waits for every job handed to the saver (SessionSaver::fence()),
    // telling every client first when one is still being written, since
    // nothing is answered meanwhile; their replies go out before the next.
    // Before the session leaves or renames its folder. Not bounded: giving
    // up would leave a save writing a folder whose lock is let go, and a
    // save across volumes may take minutes (ADR-0018, Consequences).
    void fence_saver(const char* notice);
    // At every session open: a Tone Match model its plugin states name that
    // is missing or corrupt, and a personal-non-commercial one, as held
    // notices (ADR-0323 section 2; engine_control_server_tonematch.cpp).
    void announce_tonematch_assets();
    void offer_orphans();
    // A take recording, asked for, or closing: its files are in Audio Files
    // and no source names them yet.
    bool takes_in_flight() const;
    // A take recording or asked for. One closing has its punch range in its
    // files already, so the range is free again.
    bool take_open_or_requested() const;
    // The offer taken back, with an empty RecoveryOffer, if one stands.
    void withdraw_orphans();

    // The control thread's: clients reassembling a large message, clients
    // waiting for a slot (in arrival order), and bytes handled since the
    // backlogs were last brought down.
    std::set<ClientId> large_;
    std::deque<ClientId> parked_;
    std::map<ClientId, std::size_t> handled_;
    std::map<ClientId, LoadInParts> loads_;
    // Bumped by every Load, so a Snapshot encoded from the session before
    // never moves the new one's undo floor.
    uint64_t session_generation_ = 0;
    bool sending_snapshot_ = false;

    // The Snapshot worker's queue; its own lock, never held with mutex_.
    std::mutex jobs_mutex_;
    std::condition_variable jobs_wake_;
    std::deque<std::shared_ptr<SnapshotJob>> jobs_;
    bool jobs_stop_ = false;
    std::thread encoder_;
    std::weak_ptr<SnapshotJob> last_job_;
    bool overflowed_ = false;
    // Set by the worker when a Snapshot is ready; under mutex_, so the
    // control thread's wait sees it.
    bool snapshot_ready_ = false;
    // File > Save (ModelAction::Save) on the saver thread, which sets
    // save_ready_ under mutex_ when a result waits; answered in tick().
    std::unique_ptr<SessionSaver> saver_;
    bool save_ready_ = false;
    // A Save, handed to the saver; false when it was refused at once.
    bool save(ClientId from, const api::ModelRequest& m, std::string& why);
    // A Save As or Save Copy In, the same way.
    bool save_as(ClientId from, const api::ModelRequest& m, std::string& why);
    // The saver's Save As result: the new folder entered unless a copy,
    // then the reply.
    void finish_save_as(const SessionSaver::Done& d);
    // Hands the saver an autosave when one is due.
    void autosave_when_due();
    // The session's file as the engine knows it, from the last Load of a
    // file or Save; empty for a session with none, which is autosaved only
    // while its folder is Untitled (ADR-0018 update of 2026-11-03).
    std::string session_file_;
    // Saves handed to the saver and not yet answered: no untitled autosave
    // meanwhile, since the Save may rename the folder and covers the edits.
    int saves_in_flight_ = 0;
    // Deletes the untitled autosave once a Save has given the session a file.
    void drop_untitled_autosave();
    // The document revision the session file or the autosave holds, as far
    // as the engine knows: no autosave while the document is still at it.
    uint64_t covered_revision_ = 0;
    // The revision a Save or Save As handed over held, for when it lands.
    uint64_t submitted_revision_ = 0;
    // The autosave in flight's revision and covered_revision_ before it,
    // put back when it fails.
    uint64_t autosave_revision_ = 0;
    uint64_t autosave_prior_revision_ = 0;
    uint64_t next_autosave_ms_ = 0;
    bool autosave_soon_ = false;        // a take landed
    bool autosave_in_flight_ = false;   // one at a time
    bool autosave_failed_said_ = false; // a failure is said once, until one succeeds
    bool save_as_in_flight_ = false;
    // Restore from autosave (ADR-0303), in session_restore.cpp.
    // DiscardAutosave ("Revert to saved") turned into a Load of the saved
    // file, read from disk; that Load then sets the autosave aside.
    bool discard_as_load(api::ModelRequest& m, std::string& why);
    // A restore Load: `next` loads the autosave of `file` when it is newer
    // and loads; false (and `next` untouched) otherwise, so the file opens.
    bool load_restoring(model::Document& next, const std::string& file);
    // After a Load that opened: the autosave set aside for a discard, and
    // the restored session made dirty against its file.
    void finish_restoring_load(bool discarding);
    // The edits no autosave holds yet, handed to the saver as the server
    // stops or the last interface leaves (Options::final_autosave).
    void final_autosave();
    bool discard_pending_ = false;
    bool restoring_ = false;
    // The Load just handled opened the autosave: its time, Unix ms, for the
    // reply; 0 otherwise.
    uint64_t restored_at_ms_ = 0;
    // The bytes the session was restored from, handed to the saver with the
    // next autosave so it replaces that file instead of setting it aside.
    std::string adopt_autosave_;
    // The autosave the Load being handled passed over as older than its file,
    // said once the session is open.
    std::string outdated_autosave_;
    // Results to their clients, and the saver told what the transport does.
    void follow_saver();
    std::atomic<uint64_t> snapshots_encoded_{0};
    std::atomic<uint64_t> snapshots_asked_{0};
    std::atomic<uint64_t> longest_copy_us_{0};

    std::mutex mutex_;
    // The control thread's sleep: notify() after anything set under mutex_
    // for it, and the plug-in hosts' handles beside (run()).
    platform::WaitSet wake_;
    std::condition_variable room_;
    std::deque<Inbound> inbound_;
    // Bytes delivered and not yet handled, per client attached.
    std::map<ClientId, std::size_t> backlog_;
    std::atomic<std::size_t> peak_backlog_{0};
    std::atomic<std::size_t> peak_large_{0};
    ClientId next_client_ = kFirstClient + 1;
    bool stopping_ = false;
    std::atomic<bool> running_{false};
    std::atomic<std::size_t> client_count_{0};
    std::atomic<uint64_t> refused_{0};
    std::atomic<uint64_t> orphan_writes_{0};
    std::thread thread_;

    struct HeldReply {
        ClientId to = 0;
        uint64_t seq = 0;
    };
    // Record requests waiting for the residency gate, answered together.
    std::vector<HeldReply> held_records_;

    uint64_t next_housekeeping_ns_ = 0;
    bool fatal_said_ = false;
    int failed_take_ = 0;
    bool take_failed_shown_ = false;

    // LTC sync (ltc_sync_control.h) and its standing event. Last, so it is
    // destroyed first: its client detaches from a server still whole.
    std::unique_ptr<LtcSyncControl> ltc_;
    std::string ltc_event_;
    void install_ltc_sync();

    // The device set (device_set_control.h) and its standing event.
    std::unique_ptr<DeviceSetControl> device_set_;
    std::string device_set_event_;
    void install_device_set();

    // The standing MissingMedia set as sent (ADR-0301); empty when none.
    std::string missing_media_;
    // The set that event carries; compared with each build's report, so it
    // is sent once per change (engine_control_server_missing.cpp).
    api::MissingMedia missing_said_;
    void say_missing_media();
    // A RelinkSource while a take records, in the contract's words.
    std::string relink_refusal(model::MemberRef member) const;
    // Every RelinkSource of `op` given a path inside the session folder,
    // copying a file chosen outside it in first (ADR-0301, ADR-0018).
    bool relinks_into_folder(model::Operation& op, std::string& why);
};

}  // namespace sonora

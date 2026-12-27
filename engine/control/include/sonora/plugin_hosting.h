// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's plugin side on the control thread (ADR-0012 §5.3, §8, and
// its amendment of 2026-10-14): one object owning engine/plugin_client's
// PluginClient, HostSupervisor and every SupervisedChain, and the
// PluginChainRunner the session calls, for one backend activation
// (amendment item 4). It lives on the document thread beside
// PlaybackController: the control server shows it every document, polls it
// every turn, and uses resolve() as the plan builder's ChainResolver.
// Nothing here runs on the audio thread, and nothing here waits: hosts are
// started and noticed from poll(). Probes are the scan worker's (the
// amendment of 2026-10-19, item 3, "one owner of probes"): a plugin the
// catalog cache already has costs no probe at all; a miss is asked of the
// worker, ahead of its scan, and its answer read from the worker's catalog.
// An answer kept for the run is dropped when a newer catalog changes its
// record (a rescan). A running chain is not touched by that: while the
// document describes it unchanged it keeps playing on its own table, even
// when the rescan lost or blocked one of its plugins, and the new answer
// applies at its next start.
//
// One chain per track with an active insert (§2). What a chain plays while
// it has no Ready host follows the amendment's item 1: until its host is
// Ready, a chain plays what the playing plan already played for it.
//   running             its host's slot and checked latency
//   edited while running  the old host's binding until the new one is Ready;
//                       a start the document no longer describes (an undo
//                       before Ready) is abandoned and killed (change H)
//   new on a track      unbound, latency 0: dry and aligned, as before
//   restarting          the dead host's binding and latency (change A)
//   down, starting with the session, hosting disabled: kSilentChannelSlot,
//                       with the last checked latency (0 when none)
//   missing or refused instances are left out (changes B and C); a chain
//                       with none left is no chain, dry, its faults shown
//
// Retiring by epoch (item 2): a slot, a store and a node state named by a
// plan leave only once no live plan is older than the first plan built
// without them (PlaybackController::oldest_live_epoch).
//
// An edit is a new SupervisedChain with its own store and node state,
// seeded from the document; a restart keeps its store (change F). What the
// document changed while that host started is posted once its store is in
// a plan. A session opened (start-up or ModelAction::Load, the same session
// reloaded included) starts every chain afresh: ids are per session.
//
// Parameter changes are tagged with a plan epoch (Session::post_plugin_param):
// the playing plan's, or the first plan built with the chain's store when
// that one is newer (a chain just swapped in). A change the audio thread
// drops (its plan replaced before it was drained) is re-posted from the
// document, bypass included, at most every 100 ms.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/plugin/telemetry.h"
#include "sonora/model/operations.h"
#include "sonora/plan_graph.h"
#include "sonora/platform/wait_set.h"
#include "sonora/plugin_hosting_state.h"
#include "sonora/late_plugins.h"
#include "sonora/plugin_insert_counts.h"
#include "sonora/render_solo.h"
#include "sonora/session_files/session_plugin_verify.h"

namespace sonora {

class Session;
class PluginChainRunner;
class PluginEditorLink;
struct LaneTarget;
class PluginScanner;
namespace plugin_client {
class PluginClient;
class HostSupervisor;
class HostProcess;
class SupervisedChain;
}  // namespace plugin_client
namespace platform {
class ChildProcess;
}

struct PluginHostingConfig {
    std::string host_path;             // sonora-plugin-host
    std::vector<std::string> bundles;  // --bundle, for probes and hosts
    uint32_t sample_rate = 48000;
    uint32_t block_frames = 128;       // the backend's period (item 4)
    uint32_t max_block_frames = 1024;  // the session's PlaybackConfig::max_block_frames
    // Stores and node states: the session's PlaybackConfig::max_param_stores.
    uint32_t max_stores = 256;
    uint64_t ready_timeout_ms = 10000;
    std::string scratch_dir = "/tmp";
    // ADR-0029 §6: where each instance's makePath folder is made,
    // "<root>/<run>/<session>/<insert id>/", outside the session folder,
    // which moves at its first Save and at Save As. Empty:
    // $XDG_STATE_HOME/sonora/plugin-scratch, else
    // ~/.local/state/sonora/plugin-scratch. A run whose engine is gone is
    // removed when the next one starts.
    std::string plugin_scratch_root;
};

class PluginHosting final : public RenderSolo, public PluginCounts {
public:
    // Builds the client for config.block_frames and two-channel chains,
    // the supervisor (the host's --version, the sealed clock) and the
    // runner, and installs the runner in the session. When the supervisor
    // refuses (a host of other versions, no seal), ok() is false and every
    // active chain plays silent, faulted (§5.5). `scanner` answers the
    // chains' probes and outlives this object (the control server owns
    // both); the caller runs its exchange() every turn.
    PluginHosting(Session& session, PluginHostingConfig config, PluginScanner& scanner);
    // Teardown order (item 4): the runner leaves the session; the caller
    // has deactivated the backend or seen a callback pass since; chains,
    // supervisor, client. Every host is asked to stop first and the whole
    // set gets one grace (2 s) before it is killed, not one per host.
    ~PluginHosting() override;
    PluginHosting(const PluginHosting&) = delete;
    PluginHosting& operator=(const PluginHosting&) = delete;

    bool ok() const { return ok_; }
    const std::string& why() const { return why_; }

    // The document changed. `opened`: it is a session just opened (start-up
    // or ModelAction::Load), whose chains all start afresh, from their
    // saved state, silent until Ready (item 1); no host of the document it
    // replaces is kept. Starts
    // probes and hosts for chains whose instances changed, abandons starts
    // the document no longer describes, and posts changed values (bypass,
    // params) to running chains. Never waits.
    void show(const model::Snapshot& doc, bool opened);
    // plugin.retry (ADR-0012 §5.3): the strip's chain is started again. The
    // scan forgets what it recorded of each of its refused plug-ins and
    // probes them again, a refusal a host reported is lifted, and a chain
    // left down is dropped; the next show() builds it. False, with `why`,
    // when the strip has no chain. A plug-in the operator blocked stays so.
    bool retry(const model::Snapshot& doc, std::size_t strip, std::string& why);

    struct PollResult {
        // A chain became Ready, went silent, or its latency moved: build a
        // plan from the document again.
        bool replan = false;
        // Values moved in a plugin's own editor (host gestures, §8): applied
        // to the document by the caller, which sends every replica the
        // update.
        std::vector<model::Operation> ops;
    };
    // Every turn of the control loop. `oldest_live_epoch`: the controller's,
    // for retiring by epoch.
    PollResult poll(uint64_t now_ms, const model::Snapshot& doc, uint64_t oldest_live_epoch);

    // PlaybackController's ChainResolver.
    void resolve(const model::TrackEdit& track, uint32_t engine_track, ChainBinding& binding);
    // PlaybackController's TailResolver: the host of the chain the strip
    // had, while it is played out.
    bool resolve_tail(model::Id strip, ChainBinding& binding);
    // PlaybackController's LaneResolver: the key against the instance table
    // of the host resolve() binds, never the catalog's, so the index is the
    // one the bound store has. False while no running host has the insert,
    // or its plugin has no such key.
    bool resolve_lane(const model::TrackEdit& track, model::Id insert, const std::string& key,
                      LaneTarget& target) const;
    // A plan was built with `epoch`, after resolve() was asked for each
    // chain in it.
    void built(uint64_t epoch);

    // A client's PluginParameterChange (§8): resolved against the running
    // instance's own Loaded key table, refused outside the parameter's
    // range. False with `why` when it cannot be applied.
    bool set_param(model::Id insert, const std::string& key, float value, std::string& why);

    // Render in place (ADR-0051). Whether the chain of `track` is running as
    // the document describes it: a host Ready and bound, none starting or
    // restarting, no faults standing for its inserts. Only such a chain is
    // rendered.
    bool chain_ready(model::Id track) const;
    // ---- settings a plug-in reads only when activated (ADR-0237, amendment
    // of 2026-12-27: quality, look-ahead, crossover count). When the document
    // changes one, the chain is re-created off the audio thread with its
    // live state and bridged to; poll() does it once the values settle.
    // `hold`: a take is open or closing, or a bounce or render runs: nothing
    // is re-created until it ends. Set every turn before poll().
    void hold_reconfigure(bool hold) { hold_reconfigure_ = hold; }
    // A real-time bounce records the live hosts: a native plug-in's audition
    // (A/B, delta, a mono check) is silent until it ends (ADR-0389 section 6).
    // Set before the roll starts, then every turn.
    void set_printing(bool on);
    // A chain still plays a setting the document no longer has: a real-time
    // bounce would print it.
    bool reconfiguring() const;
    // The blocks the chain of `track` has not played from its host: misses,
    // non-finite blocks and silent blocks, over the host's life. Only ever
    // rises while the host runs; 0 when there is none. A render compares two
    // readings and refuses its file when they differ.
    uint64_t chain_misses(model::Id track) const;
    // The late blocks of every strip whose chain has a host, tracks, buses
    // and the Master (late_plugins.h), into a buffer the caller keeps.
    void late_chains_into(std::vector<LateChain>& out) const;
    // Process Selection through one insert (ADR-0087 §4, render_solo.h): the
    // other inserts of the chain bypassed on its host for the render, the
    // document untouched. The override is the chain's, so every post of its
    // values honours it, a forced repost of dropped changes included, until
    // render_unsolo() republishes the document's bypass; a session opened or
    // the chain dropped forgets it.
    bool render_solo(model::Id track, model::Id insert) override;
    void render_unsolo(model::Id track) override;

    // Standing faults by insert id (item 5): the text names the plugin,
    // track and slot. An insert not here has none standing.
    const std::map<model::Id, std::string>& faults() const { return faults_; }
    // State-block flags for an insert (api InsertFlag bits Running,
    // Restarting, Faulted, Missing; the caller adds Present, Active and
    // Bypassed from the document).
    uint32_t insert_flags(model::Id insert) const;
    // The insert's own latency in frames, without its host's block
    // (insert_latency.h); 0 with no host running it or when it is not known.
    uint32_t insert_latency(model::Id insert) const override;
    // LV2 worker messages refused for an insert because a ring was full
    // (host_control.h Fault{WorkRefused}), over every run; only rises.
    uint64_t work_refused(model::Id insert) const override;
    // Touches of a parameter an insert's plugin offers no dense index for
    // (Fault{ParamUnmapped}), over every run; only rises.
    uint64_t param_unmapped(model::Id insert) const override;
    // Touches lost in a track's host before they reached the engine
    // (Fault{EventsDropped}), over every run; only rises.
    uint64_t touches_lost(model::Id track) const override;
    // Non-standing notices since the last call (ADR-0012 change G): the
    // first worker refusal, unmapped touch or lost touch of an insert (a
    // chain, for lost touches) in a run. The server posts each once, to the
    // clients attached then.
    std::vector<std::string> take_notices();
    // Notices the operator must see whenever they look, not only the clients
    // attached when it happened: a file path the host refused for a plugin
    // (Fault{Plugin} with a count, ADR-0029 §6), so a file the plugin keeps
    // may be missing from the session. Those said since the last call, once
    // a run per insert: the server sends each to the clients attached now,
    // and replays held_notices() to one that attaches later.
    std::vector<std::string> take_held_notices();
    // Every held notice standing, by insert id (0: the run's own), for an
    // interface that attaches later: one per insert however often its chain
    // was built again, none of a session opened before this one, and none
    // for an insert the document no longer has.
    const std::map<model::Id, std::string>& held_notices() const { return held_; }

    // Chains still starting with the session (for "Loading plug-ins (n of
    // m)"); 0 of 0 when none.
    uint32_t loading() const;
    uint32_t loading_total() const { return loading_total_; }

    // Host processes alive, retiring and stopping ones included. For tests
    // and the log.
    uint32_t hosts() const;

    // What the control thread sleeps on beside its clients (M3 on #78):
    // each host's exit handle while it runs and, while frames wait for it,
    // its socket for writing, whoever holds the host. The turn that wakes
    // runs poll(), which services each (reaps the exit, sends the frames).
    // Replaces `out`'s contents; empty when hosting is disabled.
    void watch(std::vector<platform::WaitSet::Watch>& out) const;

    // One insert's latest telemetry frame (ADR-0057), as its plugin's
    // process() last published it.
    struct TelemetryRead {
        model::Id insert = 0;
        model::PluginRef plugin;
        plugin::TelemetrySnapshot snapshot;
        plugin::TelemetryBlock* block = nullptr;  // writable view (ADR-0272)
    };
    // Appends a frame for every insert of every running host that has
    // published one: what the control thread reads each turn, before the
    // throttle (api::TelemetryThrottle) decides what is sent. Never waits
    // and never touches the audio thread: it reads the engine's own mapping
    // of each host's telemetry region.
    void read_telemetry(std::vector<TelemetryRead>& out);

    // What the running host of `insert` reads for `key` (empty: its bypass)
    // in its channel's last-value table: the store as the last submit
    // copied it. False when the insert has no running host or no such key.
    // For tests and diagnostics.
    bool host_value(model::Id insert, const std::string& key, float& value);

    // A host message of the chain on `track` (what poll() takes from each
    // chain): gestures post the value to the chain and, at their end, give
    // the document an op. Public so the mapping is testable without a
    // plugin editor.
    void handle_host_message(model::Id track, const std::string& bytes, const model::Snapshot& doc,
                             std::vector<model::Operation>& ops);

    // ---- FlushPluginState (§8, contracts/api messages.h; host_control.h,
    // State). The caller writes the states' files durably between
    // take_flushes() and states_saved(), so the document never names a
    // state the medium does not hold.

    // One instance's state as its host answered GetState.
    struct StateRead {
        model::Id insert = 0;
        std::string sha256;  // of `bytes`; empty: the plugin keeps no state of its own
        std::string bytes;   // a StateBlob
        // The plugin files the state names (ADR-0029 §6), relative to the
        // flush's save_dir, each checked against model::plugin_file_problem
        // and the per-state byte cap. The caller makes them durable (and
        // checks each is there with its size) before states_saved names them.
        std::vector<model::PluginFileRef> files;
    };
    struct Flush {
        uint64_t id = 0;
        std::vector<StateRead> states;
        // One line per insert whose state could not be had, naming plugin,
        // track and slot, for the client's Failed reply.
        std::vector<std::string> failed;
        // The absolute session folder the hosts saved the files into.
        std::string save_dir;
        // Read to re-create the chain, never handed out by take_flushes().
        bool for_reconfigure = false;
    };
    // Sends GetState to the running host of each instance of `insert` (0:
    // of every insert); never waits. An insert with no running instance
    // (inactive, missing, its chain still starting) is left out: its last
    // state is the document's. One whose chain is restarting or down is a
    // failure. Each GetState names the session folder as save_dir; with
    // `no_copy` (a take is open or closing) it carries kGetStateNoCopy, so a
    // host copies and hashes nothing while the disk thread records, and a
    // state whose file is not in the folder yet fails ("saved after the
    // take"). `only_track` not 0: that strip's inserts alone. Returns the
    // flush's id, never 0.
    uint64_t request_states(model::Id insert, const model::Snapshot& doc, bool no_copy = false,
                            model::Id only_track = 0);
    // Flushes with every request answered or failed: a host that stops,
    // restarts or is replaced before answering fails its requests, and one
    // that has not answered within state_reply_timeout_ms (60 s for a save
    // that may copy files, else kReplyTimeoutMs) fails them and is killed
    // (host_control.h, timeouts), which takes the crash path. A GetState
    // that may copy waits until no other host is copying (ADR-0151 §1); its
    // deadline starts when it is sent.
    std::vector<Flush> take_flushes();
    // The flush's files are durable: SetInsertState for each insert still
    // in `doc` whose state differs (none for a plugin that keeps no state),
    // and each running chain holding the insert restarts from the new state
    // after a crash, not from the one it started with.
    std::vector<model::Operation> states_saved(const Flush& flush, const model::Snapshot& doc);
    // SIGKILL to the running host of the chain on `track`, as a plugin's
    // crash would end it. For tests; false when it has none.
    bool kill_host_for_test(model::Id track);

    // ---- plug-in editors (ADR-0088): the window is the host's; this only
    // sends the request and reports what comes back, through the link.
    // Null: no editor service (replies are dropped). Not owned.
    void set_editor_link(PluginEditorLink* link) { editor_link_ = link; }
    // OpenEditor (empty parent token, decision 4) to the running host of
    // `insert`: the request id, never 0, and the track whose host it went
    // to; 0, with `why`, when no running host has the insert or its host is
    // restarting or would not take the message.
    uint32_t open_editor(model::Id insert, model::Id& track, std::string& why);
    // CloseEditor to that host; nothing when none runs the insert.
    void close_editor(model::Id insert);
    // Editor request ids: the top half of the range, never a GetState's.
    static constexpr uint32_t kEditorRequestBase = 0x80000000u;

    // ---- file slots (ADR-0345; contracts/plugin set_file.h, wire 7). The
    // host loads the file; the caller then saves the insert's state (the
    // FlushPluginState path above) so the session holds a copy by hash.
    struct FileSetDone {
        uint32_t request = 0;
        model::Id insert = 0;
        bool ok = false;
        std::string text;  // the reason when !ok: the plug-in's or the host's
    };
    // SetFile to the running host of `insert`: the request id, never 0; 0,
    // with `why`, when no running host has the insert, it is restarting, a
    // SetFile for it is still out (one at a time, set_file.h), or the host
    // would not take the message.
    uint32_t set_file(model::Id insert, const std::string& slot, const std::string& path, std::string& why);
    // The SetFiles answered, or failed because their host stopped, was
    // rebuilt or was killed for not answering, since the last call.
    std::vector<FileSetDone> take_file_sets();
    // File request ids: between the GetStates' and the editors'.
    static constexpr uint32_t kFileRequestBase = 0x40000000u;

    // The parameter keys of the probe answer cached for `host_id` (any
    // channel count); false when none is Ok. For tests.
    bool probe_answer_for_test(const std::string& host_id, std::vector<std::string>& keys) const;
    // Cached answers dropped because the worker's record for them changed.
    uint64_t probe_answers_dropped() const { return answers_dropped_; }

    struct Probe;
    struct Member;
    struct Chain;

private:
    // The probes this run has, by (plugin id, channels).
    Probe* probe_for(const model::PluginRef& plugin, uint16_t channels);
    // Asks the scan worker for the probes not yet asked.
    void start_probes();
    // True when an answer arrived in the worker's catalog.
    bool poll_probes();
    // The chain's spec as the document and the probes describe it now; false
    // while a probe runs.
    bool desired_spec(const model::TrackEdit& track, const model::Snapshot& doc, Chain& c);
    // The channels desired_spec() runs `insert` at (ADR-0367).
    static uint16_t run_channels_of(const Chain& c, model::Id insert);
    // `live_states`: the running chain re-created for a setting, each
    // instance from this state instead of the document's.
    void start_pending(Chain& c, const model::Snapshot& doc, const std::vector<Member>& want,
                       const std::map<model::Id, std::string>* live_states = nullptr);
    // Re-creating a chain for a reconfiguring value (plugin_hosting_reconfigure.cpp).
    void follow_reconfigure(Chain& c, const model::Snapshot& doc, uint64_t now_ms);
    bool reconfigure_waiting(const Chain& c, const model::Snapshot& doc) const;
    // Whether the chain could be started again as it runs now, `want` its
    // members; Wait while a probe is asked again.
    enum class Respawn { Yes, Wait, No };
    Respawn can_respawn(Chain& c, const model::Snapshot& doc, std::vector<Member>& want);
    void capture_states(Chain& c, const model::Snapshot& doc);
    void drop_capture(Chain& c);
    // Whatever was started is let go; the values settle again first.
    void defer_reconfigure(Chain& c);
    // The re-created or edited chain is bound: what it was activated with.
    void reconfigured(Chain& c);
    void reconfigure_failed(Chain& c, const model::Snapshot& doc, const std::vector<float>& values,
                            const std::string& why);
    // The track's active inserts in slot order, whatever their probes say.
    static std::vector<Member> document_members(const model::TrackEdit& track);
    void retire(std::unique_ptr<plugin_client::SupervisedChain> chain, uint32_t store, uint32_t node);
    // A start no plan names, let go: stopped without waiting, reaped from
    // poll(); its store and node state are free at once.
    void abandon_pending(Chain& c);
    // A chain leaving (track gone, nothing left to run, a session opened).
    // `play_out`: the document still has the strip, so its running host is
    // kept as the strip's tail (tails_).
    void drop_chain(Chain& c, bool play_out = false);
    void release_tail(model::Id track);
    // Tails whose first plan has played: let go, one more plan asked for.
    bool finish_tails(uint64_t now_ms);
    // The chain `c`'s running one replaced is named in no plan from here on.
    void release_prev(Chain& c);

public:
    // A chain edit's bridge is in flight: the replaced host waits for the
    // blocks the swap plan must play (or a removed chain's host is being
    // played out), which only the audio thread counts
    // and may not signal, so the control thread looks on its short period
    // instead of its idle one.
    bool bridging() const;

private:
    void recompute_faults(const model::Snapshot& doc);
    // The running host's Loaded: instances whose saved state it refused.
    void note_refused_states(Chain& c, const model::Snapshot& doc);
    // The document's values the running chain's store does not have yet;
    // `force`: every one of them, bypass included (a dropped change).
    void post_values(Chain& c, const model::Snapshot& doc, bool force = false);
    // The epoch a change for the chain's store is tagged with; 0 while no
    // plan built names the store.
    uint64_t post_epoch(const Chain& c) const;
    // The changes kept for a retry, sent again while the store is in a plan.
    void flush_retry(Chain& c);
    // One change to the running store, or kept for a retry, newest wins.
    void post(Chain& c, uint32_t instance, uint32_t param, float value);
    // The running host's messages taken and mapped (poll does it every
    // turn). True when its latency moved.
    bool take_messages(Chain& c, const model::Snapshot& doc, std::vector<model::Operation>& ops);
    // Gestures a host left open (it died or was replaced mid-touch): the
    // last value touched goes to the document, as GestureEnd would have
    // (host_control.h, "A host that dies leaves gestures open").
    void close_gestures(Chain& c, const model::Snapshot& doc, std::vector<model::Operation>& ops);
    uint32_t take_store();
    uint32_t take_node();
    // The session folder, absolute, as the hosts are given it.
    std::string session_dir() const;
    // The insert's makePath folder for this session, made; empty when there
    // is no scratch root or it could not be made (then said once).
    std::string scratch_for(model::Id insert, const std::string& who);
    // Running and pending chains follow a moved session folder (their next
    // restart's Load names the new one).
    void follow_session_dir();
    // A held notice for `insert` (0: the run's), standing until the session
    // changes or the insert leaves the document.
    void hold(model::Id insert, std::string text);
    // GetState requests: a host that answers, a bound host that changes
    // (restart, edit, chain dropped), one past its deadline.
    void take_state_reply(model::Id track, const std::string& bytes);
    void fail_state_requests(model::Id track, const std::string& why);
    // The running host of `insert` and its instance there; null, with
    // `why`, when there is none or it is restarting.
    plugin_client::HostProcess* running_host(model::Id insert, model::Id& track, uint32_t& instance,
                                             std::string& why);
    void take_file_set(model::Id track, const std::string& bytes);
    void fail_file_sets(model::Id track, const std::string& why);
    void follow_state_requests(uint64_t now_ms);
    // Sends the GetStates PluginStateRequests says are due; one that cannot
    // be sent fails, which may let the next copying one go.
    void send_due_states(uint64_t now_ms);
    // GetState for one running instance, queued for `f`.
    void ask_state(const Flush& f, Chain& c, uint32_t instance, const std::string& who, bool no_copy);
    void finish_flush_if_done(uint64_t flush);
    // A session opened: each state's plugin files hashed against their
    // digests now, before a take (ADR-0151 §2); a bad one is held by name.
    void verify_plugin_files(const model::Snapshot& doc);
    // Every strip that may carry a chain, as a TrackEdit (ADR-0244): the
    // document's tracks, then each aux return and the Master that holds an
    // insert (model::insert_chain_strips' bus and Master entries). Cached by
    // edit state, which is immutable.
    const std::vector<std::shared_ptr<const model::TrackEdit>>& strips(const model::Snapshot& doc) const;
    // The running host is let go (an edit swapped it, the chain dropped):
    // CloseEditor for each of its instances, so no window outlives the
    // chain while the host waits to retire, and the link told why.
    void editors_gone(Chain& c, const std::string& why, bool close_windows);

    Session& session_;
    PluginHostingConfig config_;
    mutable std::shared_ptr<const model::EditState> strips_of_;
    mutable std::vector<std::shared_ptr<const model::TrackEdit>> strips_;
    PluginScanner& scanner_;
    bool ok_ = false;
    std::string why_;
    // The document last shown: what render_unsolo() republishes.
    model::Snapshot shown_;
    std::unique_ptr<plugin_client::PluginClient> client_;
    std::unique_ptr<plugin_client::HostSupervisor> supervisor_;
    std::unique_ptr<PluginChainRunner> runner_;

    // Answers by (plugin id, channels), each from the worker's record; one
    // whose record a newer catalog changed or lost is dropped (poll_probes).
    std::map<std::pair<std::string, uint16_t>, std::unique_ptr<Probe>> probes_;
    uint64_t catalog_serial_ = 0;
    uint64_t answers_dropped_ = 0;
    std::map<model::Id, std::unique_ptr<Chain>> chains_;   // by track id

    struct Retiring {
        std::unique_ptr<plugin_client::SupervisedChain> chain;
        uint32_t store;
        uint32_t node;
        uint64_t first_epoch_without = 0;  // 0: not yet built without it
        // The track whose running chain replaced this one and still names
        // it in its plans as the previous binding (ADR-0012, amendment of
        // 2026-11-29); 0 once it does not. A plan naming it so is not one
        // built without it.
        uint64_t prev_of = 0;
        // The same for the strip that names it as its tail (tails_).
        uint64_t tail_of = 0;
    };
    // A chain whose last insert left while its host ran (ADR-0012, amendment
    // of 2026-11-29, "the last insert"): by strip, the channel and node the
    // plans name on an unbound node so the audio thread plays the host out
    // into the dry signal. Kept until the first such plan has played a few
    // blocks; emptied when a session opens.
    struct Tail {
        uint32_t slot = 0;
        uint32_t generation = 0;
        uint32_t node = 0;
        uint16_t out_channels = 0;  // what the chain left: 2 when it widened (ADR-0367)
        bool named = false;     // resolve() named it in the plan being built
        uint64_t epoch = 0;     // the first plan that named it; 0: none yet
        uint64_t blocks = 0;    // blocks begun when that plan was first seen playing
        uint64_t ms = 0;        // and when; 0: not seen yet
    };
    std::map<model::Id, Tail> tails_;
    std::vector<Retiring> retiring_;
    std::vector<std::unique_ptr<plugin_client::SupervisedChain>> stopping_;
    // Operations from show() (gestures a dropped chain left open), handed
    // out by the next poll().
    std::vector<model::Operation> deferred_ops_;
    bool reshow_ = false;
    bool hold_reconfigure_ = false;
    std::vector<uint32_t> free_stores_;
    std::vector<uint32_t> free_nodes_;
    uint64_t last_built_epoch_ = 0;

    std::map<model::Id, std::string> faults_;
    std::map<model::Id, uint64_t> work_refused_;
    std::map<model::Id, uint64_t> param_unmapped_;
    std::map<model::Id, uint64_t> touches_lost_;  // by track
    std::vector<std::string> notices_;
    // Standing held notices by insert id (0: the run's own, no scratch
    // root), one each, the latest replacing the last; and the ids said
    // since take_held_notices().
    std::map<model::Id, std::string> held_;
    std::vector<model::Id> held_new_;
    uint64_t memlock_said_ = 0;  // region lock refusals already announced
    // "<scratch root>/<pid>-<n>": this object's makePath folders, removed
    // with it; empty when there is no root. A session opened takes the
    // next `session_serial_`, so ids reused by the next session never share
    // a folder with the last one's.
    std::string run_dir_;
    uint64_t session_serial_ = 0;
    std::set<model::Id> scratch_failed_;
    std::string followed_dir_;
    uint32_t loading_total_ = 0;
    uint64_t dropped_seen_ = 0;
    uint64_t last_repost_ms_ = 0;

    // Outstanding GetState requests by request id, unique across hosts so a
    // reply can only be the one asked for.
    PluginStateRequests state_requests_;
    // Plugin files hashed this session (ADR-0151 §2).
    session_files::PluginFileVerifier plugin_files_;
    std::map<uint64_t, Flush> flushes_;  // waiting for answers
    std::vector<Flush> flushes_done_;
    uint64_t next_flush_ = 1;
    uint32_t next_state_request_ = 1;
    PluginEditorLink* editor_link_ = nullptr;
    uint32_t next_editor_request_ = kEditorRequestBase;
    struct PendingFileSet {
        model::Id insert = 0;
        model::Id track = 0;
    };
    std::map<uint32_t, PendingFileSet> file_sets_;  // by request id
    std::vector<FileSetDone> file_sets_done_;
    uint32_t next_file_request_ = kFileRequestBase;
};

}  // namespace sonora

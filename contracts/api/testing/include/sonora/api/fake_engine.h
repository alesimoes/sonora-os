// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine: the engine as a client sees it, with no audio, no thread and
// no disk but File > Save's (ADR-0007 §7). Owned by the provider
// (rt-engineer), so it cannot
// drift into agreeing with whatever a consumer believes: it is held to the
// same conformance suite as InProcessEngine (contracts/api/conformance),
// and engine/control's test checks that both implement the same commands.
//
// Deterministic. Requests queue in send() and are handled in the next
// poll(), which then publishes the state block once; time comes from an
// injectable clock. Every message crosses the wire codec, as in the real
// one, and the state block is written by the same StateWriter.
//
// What it does: the Engine-domain commands engine/control installs, with
// the same refusals in the same words; ParamId::Gain, and SendLevel and
// AuxGain resolved by id in its document; the model path on a
// real common/model Document, whose faders (gain, mute) it publishes when
// an update changes them, on a Resync and when it starts (connect), as the
// real one does; a track past the document's end keeps both.
// Plugins (ADR-0012 §8) on a script: a catalog
// (fake_catalog() unless Config::plugins says otherwise) sent after the
// Snapshot; insert operations accepted when they name a usable catalog
// plugin with the track's channel count; PluginParameterChange checked
// against the catalog's key and range; every insert's flags and latency in
// the state block, its chain's latency (one IPC block plus its running
// inserts') on the track, and the largest as the session's compensation;
// one standing PluginFault per active insert that is down or missing,
// cleared when it runs again or leaves the chain; values moved in a
// plugin's own editor recorded as SetInsertParams at gesture end and on
// close; FlushPluginState applying the state a plugin was scripted to
// have. No audio passes through a plugin.
//
// ModelAction::Save writes the session file and each MIDI sequence file it
// names that is not there yet, from the fake's document, through a
// temporary file and a rename, as the engine does, but syncs nothing, keeps
// no pre-migration copy and never cleans up: those are the engine's saver's
// (engine/control session_saver.h), held to its own tests. ModelAction::
// SaveAs (protocol 29) makes the new folder the same way, the active
// folder's "Audio Files/" and "MIDI Files/" hard-linked or copied in, and
// moves the fake there unless it is a copy; no backups and no autosave.
//
// The transport rolls on a script: play starts
// the playhead from where it stands at the sample rate, stop holds it,
// return to zero puts it at 0, and a take starts at the playhead, as the
// real one's does. There is no residency gate: everything is resident. A synthetic signal per channel feeds the
// meters (on by default). Scripting hooks let a UI test show engine death,
// a notice, an xrun or a fatal backend.
//
// What it is not: a place to design engine behaviour. A command the UI
// wants and the engine lacks is a request to the rt-engineer, then a change
// to both, in one PR.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/about.h"
#include "sonora/api/fake_scope_writer.h"
#include "sonora/api/loudness_monitor.h"
#include "sonora/api/plugin_files.h"
#include "sonora/api/unused_media.h"
#include "sonora/api/bounce.h"
#include "sonora/api/bounce_report.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/elastic.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/loop_preview.h"
#include "sonora/api/ltc_sync.h"
#include "sonora/api/missing_media.h"
#include "sonora/api/mix_assist.h"
#include "sonora/api/mix_plan_ab.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/api/refx_style.h"
#include "sonora/api/render.h"
#include "sonora/api/stems.h"
#include "sonora/api/engine_control.h"
#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"
#include "sonora/api/telemetry_throttle.h"
#include "sonora/api/wire.h"

namespace sonora::model {
class Document;
class LoadParts;
class PresetSteps;
struct ReplicationUpdate;
struct EditState;
struct Snapshot;
class MemberRef;
class Operation;
using Id = std::uint64_t;
}

namespace sonora::api::testing {

// A small catalog to develop insert slots against: a mono LV2 gain, a
// stereo LV2 limiter, a mono VST3 compressor with an editor, and an LV2
// plugin the scan refused.
std::vector<PluginInfo> fake_catalog();

// A four-band dynamics processor that declares the banded panel (ADR-0308):
// a 3/4 band-count choice, three crossovers, b1..b4 parameters and gain
// reduction meters, and range names. Not in fake_catalog(), so the catalogs
// interfaces were tested against stay as they were; script it in.
PluginInfo fake_band_plugin();

// A stereo compressor whose meters declare channels (ADR-0298): input as a
// stereo pair (Left, Right), a mono output, and gain reduction. Not in
// fake_catalog(), for the same reason as fake_band_plugin(); script it in.
PluginInfo fake_meter_channel_plugin();

// A corrective EQ that declares the trim panel (ADR-0345): depth, range,
// low, high and target parameters, the applied and excess curves of 24
// points, in/out/sat/trim_rms meters and the target file slot "target".
// Not in fake_catalog(), like fake_band_plugin(); script it in.
PluginInfo fake_trim_plugin();

// The file slots of an insert of fake_trim_plugin() with model id `insert`
// (ADR-0345): one slot "target" taking .json, at its default.
InsertInfo fake_trim_insert_files(uint64_t insert);

// What a dev build's engine would say about itself (ADR-0343): a fixed
// version and build id, so an interface test reads stable text.
AboutInfo fake_about_info();

// Device names for `outputs` outputs, as a rack interface reports them
// (ADR-0273): "Line Out 1" to "Line Out 10", "Phones L" and "Phones R",
// then "ADAT 1" onwards, so 10, 12 and 20 outputs each read like a device.
std::vector<std::string> fake_output_names(uint32_t outputs);

class FakeEngine final : public EngineControl {
public:
    using Clock = std::function<uint64_t()>;   // monotonic nanoseconds

    struct Config {
        uint32_t tracks = 18;   // the UMC1820's inputs, as the engine defaults to
        uint32_t outputs = 10;  // and its outputs (Hello::output_count)
        // Hello::output_names; empty: fake_output_names(outputs). A test
        // scripting a device sets it, padded or cut to `outputs`.
        std::vector<std::string> output_names;
        uint32_t sample_rate = 48000;
        uint32_t buffer_frames = 128;
        uint64_t publish_period_ns = 10'000'000;
        // What Hello announces: set either to script a version mismatch.
        uint32_t protocol_version = kProtocolVersion;
        uint32_t state_layout_version = kStateLayoutVersion;
        bool signal = true;
        Clock clock;   // empty: std::chrono::steady_clock
        std::vector<PluginInfo> plugins = fake_catalog();
        // Engine commands a later engine is to implement (planning/BACKLOG.md
        // Track 1), announced in Hello so an interface can be wired to them
        // before they land. The fake runs none of them: each is answered Ok
        // and recorded in planned_log(), so a test sees the command arrive
        // over the wire and nothing more. Interface commands and ids not in
        // the catalog are not announced. Empty by default, so --fake-engine
        // never claims a command nothing runs.
        std::vector<std::string> planned_commands;
        // Hello's capabilities. The fake parses a play range as the engine
        // does; clear this to stand in for an engine that predates it.
        // kCapabilityElastic is left out, as by an engine built without the
        // stretcher (ADR-0136 §3); added, audio.elastic is announced too.
        std::vector<std::string> capabilities = {kCapabilityPlayRange, kCapabilityBounce,
                                                kCapabilityRender, kCapabilityStems,
                                                kCapabilityPluginEditor, kCapabilityPluginGraphs,
                                                kCapabilityBounceSource, kCapabilityBouncePreFader,
                                                kCapabilityAbout};
        // What about.get answers (ADR-0343) when `capabilities` holds
        // kCapabilityAbout (on by default, as the engine announces it),
        // `protocol` replaced by Hello's.
        AboutInfo about = fake_about_info();
        // The inserts plugin.file.set and plugin.file.get (ADR-0345) know,
        // answered when `capabilities` holds kCapabilityPluginFiles (not by
        // default, as for about.get). Each set that loads moves the slot's
        // path here; a refused one leaves it.
        std::vector<InsertInfo> insert_files;
        // Non-empty: every plugin.file.set with a non-empty path fails with
        // these words, as a plug-in refusing the file would.
        std::string file_load_refusal;
        // What session.unused.scan (ADR-0358) finds, answered when
        // `capabilities` holds kCapabilityUnusedMedia. The fake reads no
        // folder: removed entries move to its trash and restore puts them
        // back here.
        std::vector<UnusedMediaEntry> unused_media;
        // More than kMaxUnusedEntries: the rest count in `more`. A path that
        // cannot go on the wire counts in `unlisted` and stays.
        // Set: every scan is refused this way (UnparsableSession with its
        // file), as a page with the refusal.
        UnusedMediaRefusalInfo unused_scan_refusal;
        // A save or close pending: scan, remove, restore and purge refused
        // Busy.
        bool unused_busy = false;
        // A remove, restore or purge that reaches this path fails there with
        // IoError, keeping what it did before (the partial rule).
        std::string unused_io_fail_path;
        // Refuses track.combine_stereo and track.split_mono with this reason,
        // as the engine refuses one that would change audio (ADR-0279). The
        // commands are announced beside kCapabilityStereoCombine only.
        std::string stereo_combine_refusal;
        // The engine's midi_max_entries (ADR-0015 §5), so a test can make a
        // Load the engine refuses without 2^24 notes.
        uint64_t midi_max_entries = uint64_t{1} << 24;
        // The engine's max_buses (ADR-0022 §8): an AddBus past it is
        // refused, as the engine refuses it.
        uint32_t max_buses = 32;
        // The session folder it announces at connect (ADR-0018 §4), an
        // absolute path. Empty: none until a Load names its file, and an
        // interface then saves where it was told to ($SONORA_SESSIONS_DIR).
        // The fake writes no audio there: it remembers which folder each
        // take was recorded in (take_folder()).
        std::string folder;
        // Whether `folder` is an Untitled one the engine made (ADR-0018 §3):
        // the first Save into a folder that does not exist renames it there.
        bool folder_untitled = false;
        // The round trip (ADR-0019, update of 2026-10-26). The outputs the
        // probe may play on, as the engine opens them; a cable from output
        // `output` to input `input` (port numbers from 1; 0: no cable) whose
        // round trip latency.measure finds, `measure_ns` after it starts,
        // with a Latency event at each of its three pings; a measurement on
        // any other pair hears nothing, and one past the ports says so.
        uint32_t latency_outputs = 2;
        struct LatencyCable {
            uint32_t output = 0;
            uint32_t input = 0;
            uint32_t frames = 0;
        };
        LatencyCable latency_cable;
        uint64_t measure_ns = 1'500'000'000;
        // The engine's --sessions root: a Load may name a folder of it with
        // no session file even before it has "Audio Files/". Empty: none.
        std::string sessions_root;
    };

    FakeEngine();
    explicit FakeEngine(Config config);
    ~FakeEngine() override;

    bool connect(std::string& error) override;
    const Hello& hello() const override { return hello_; }
    uint64_t send(const CommandRequest& request) override;
    uint64_t send(const ParameterChange& change) override;
    uint64_t send(const PluginParameterChange& change) override;
    uint64_t submit(const ModelRequest& request) override;
    void poll(Inbox& inbox) override;
    StateView& state() override { return view_; }

    // --- scripting ---------------------------------------------------------
    // The engine stops answering: no reply, no event, no publish, so the
    // heartbeat stands still and StateView::engine_alive() goes false.
    void die() { dead_ = true; }
    // The same, from monotonic time `ns` on.
    void die_at(uint64_t ns) { death_ns_ = ns; }
    void post_event(const EngineEvent& event);
    void set_health_flags(uint32_t flags) { health_ = flags; }
    void add_xruns(uint32_t n) { xruns_ += n; }
    void add_clock_steps(uint32_t n) { clock_steps_ += n; }
    // Capture frames lost, all tracks: counted apart from xruns (the
    // audio callback missing its deadline), as the real engine does.
    void add_overruns(uint32_t n) { overruns_ += n; }
    // Layout 5: spans played as silence, as the real engine counts them.
    void add_playback_misses(uint32_t n) { playback_misses_ += n; }
    // A locate held back for its window, kTransportLocating, until cleared.
    void script_locating(bool on) {
        transport_flags_ = on ? transport_flags_ | kTransportLocating
                              : transport_flags_ & ~uint32_t{kTransportLocating};
    }
    // A fixed peak for a track from the next publish on, instead of the
    // synthetic signal; negative goes back to the signal.
    void script_peak(uint32_t track, float peak);
    // The monitor bus's peak on `side` (0 left, 1 right) from the next
    // publish on. Unscripted (or negative), the bus follows the loudest
    // unmuted track after its gain, so a demo's master meter moves.
    void script_bus_peak(uint32_t side, float peak) {
        if (side < kBusPeakSides) bus_peaks_[side] = peak;
    }
    // One publish now, without waiting for poll().
    void publish();
    // While set, a take fails to write as a full disk would: the engine
    // says TakeFailed and raises the health flag at its next poll, and
    // stop reports the take as Failed. A later take that records cleanly
    // clears both, as the real engine's control thread does.
    void script_take_failure(bool fail) { fail_takes_ = fail; }
    // While held, a take punched out or stopped stays closing, as the real
    // engine's does until its files are in; released, it is in at once.
    // The conformance suite's take states (ADR-0023 section 5).
    void hold_takes_closing(bool hold) {
        hold_closing_ = hold;
        if (!hold) closing_take_ = 0;
    }
    // While held, a Record waits to start, as the real engine's does for
    // its window; released, a Record still waiting starts.
    void hold_record_start(bool hold);
    // While not empty, every Save is refused with `why` and writes nothing,
    // as one the disk refused would be.
    void script_save_failure(std::string why) { save_failure_ = std::move(why); }
    // While set, a Save As is taken to be still copying on the engine's
    // saver thread: a take is refused, as the real engine refuses one
    // (the fake's own Save As finishes before it replies).
    void script_save_as_copying(bool copying) { save_as_copying_ = copying; }
    // Saves written since construction.
    uint32_t saves() const { return saves_; }
    // The ratio transport.varispeed last set, 1 at every session open.
    double varispeed() const { return varispeed_; }
    // The capture inputs go away (`why` says how) or come back: an
    // InputsMissing event, the health flag and the per-track flags, as the
    // engine's housekeeping reports them.
    void script_inputs(bool connected, const std::string& why = "");
    // A new scan found `plugins`: the catalog is replaced, its generation
    // bumped and sent, as after plugin.rescan. Inserts whose plugin is gone
    // show missing.
    void script_catalog(std::vector<PluginInfo> plugins);
    // The latency a plugin reports, by catalog id, for every insert of it.
    void script_plugin_latency(const std::string& plugin_id, uint32_t frames);
    // Layout 9 counts as a host would publish them: touches of `insert`'s
    // parameters the session could not map, and the touches a track's host
    // lost. They only rise in the real engine; a script may set any value.
    void script_touches_unmapped(uint64_t insert, uint32_t count) { touches_unmapped_[insert] = count; }
    void script_touches_lost(uint32_t track, uint32_t count) { touches_lost_[track] = count; }
    // The plugin of `insert` published a frame (ADR-0057): sent to the client
    // as PluginTelemetry unless the engine's throttle would hold it back
    // (more than kTelemetryMaxHz, or a sequence the client has). Returns
    // whether it was sent. Refused for an insert that is not in the document.
    bool script_plugin_telemetry(uint64_t insert, PluginTelemetry frame);
    // The Reference view's spectra (ADR-0419), sent as given but for the
    // generation, which is the fake's own and moves at balance.analysis.reset.
    // Returns whether it was sent: not while the analysis is off, and not
    // what the codec refuses.
    bool script_balance(BalanceSpectra spectra);
    bool balance_on() const { return balance_on_; }
    // An insert's host goes down (`why` says how: a PluginFault event, the
    // faulted flag, a miss counted) or, with an empty `why`, comes back (the
    // fault cleared).
    void script_insert_fault(uint64_t insert, const std::string& why);
    // The operator moves a parameter in the plugin's own editor: the host's
    // ParamTouched. Nothing reaches a client until the gesture ends, or the
    // editor closes; then the engine applies SetInsertParams, as the real
    // one will (messages.h).
    void script_editor_change(uint64_t insert, const std::string& key, float value);
    void script_editor_gesture_end(uint64_t insert);
    void script_editor_closed(uint64_t insert);
    // The state GetState would return for an insert now, as the file it
    // would be written to: FlushPluginState records it with SetInsertState.
    void script_plugin_state(uint64_t insert, const std::string& sha256, uint64_t bytes);
    // The plugin's live value, by insert and key, as a PluginParameterChange
    // or its own editor last set it; NaN when neither has.
    float plugin_value(uint64_t insert, const std::string& key) const;

    // A take file in the session's Audio Files that no source names, as
    // its header describes it (session-format.md, "Crash recovery"). The
    // fake has no disk: it offers what is scripted, at connect and at each
    // Load, in the active folder (`folder`), whatever session `session`
    // and `session_id` name, as the engine does (ADR-0018 §6), with no
    // source at `path` and not in the document's left_takes, as a
    // RecoveryOffer, one line per take;
    // session.place_recovered puts each on the track `track_id` names at
    // `position`, `frames` long, as the engine places a whole take, one
    // undo step per take (a punch or loop take's placement is the
    // engine's, held to its own tests), or into the pool when that track
    // is gone; session.leave_recovered withdraws it and adds its paths to
    // the document's left_takes.
    struct RecoveredTake {
        std::string path;   // "Audio Files/<name>"
        std::string session = "Untitled";
        std::string session_id;
        int32_t take = 1;
        uint64_t track_id = 0;
        uint64_t position = 0;
        uint64_t frames = 0;
        uint16_t channels = 1;
        // The session folder the file is in; empty: the one active when it
        // is scripted.
        std::string folder;
    };
    void script_recovered_take(RecoveredTake take) {
        if (take.folder.empty()) take.folder = folder_;
        recovered_.push_back(std::move(take));
    }

    // The linear level channel `ch` shows at `t_s` seconds: a level of its
    // own per channel, so a meter showing a neighbour's signal is visible.
    // Channel 10 (index 9) goes just over full scale for 50 ms every 7 s.
    static float level_at(uint32_t ch, double t_s);
    // The Engine-domain commands this build's engine implements.
    static const std::vector<std::string>& engine_commands();
    // Every Config::planned_commands request received, as {command, target}.
    struct PlannedCall {
        std::string command;
        int32_t target;
    };
    const std::vector<PlannedCall>& planned_log() const { return planned_log_; }
    // Every session.consolidate accepted, as parsed. A tracks= request
    // (ADR-0288) is accepted only with kCapabilityConsolidateBatch in
    // Config::capabilities and is one entry, `extra` holding the rest.
    const std::vector<ConsolidateArgument>& consolidate_log() const { return consolidate_log_; }
    // Every audio.elastic request accepted, as parsed (ADR-0136). The fake
    // stretches nothing: it checks the request against its document's region
    // with the engine's words, answers Ok and records it here.
    const std::vector<ElasticRequest>& elastic_log() const { return elastic_log_; }
    // The loop preview (ADR-0260), with Config::capabilities holding
    // kCapabilityLoopPreview. The fake reads no file: a path it was given
    // here decodes to `seconds` at the loop's own tempo; any other does not
    // decode. finish_loop_preview() plays the one sounding to its end.
    void add_loop_file(const std::string& path, uint32_t seconds) { loop_files_[path] = seconds; }
    void finish_loop_preview();
    // The preview sounding now; empty when none.
    const std::string& loop_preview_playing() const { return loop_preview_; }
    // Missing media (ADR-0301): the standing set, posted now and sent to a
    // client that attaches later while it is not empty; an empty set clears
    // it. The fake opens no file, so a test says what is missing.
    void set_missing(const MissingMedia& missing);
    // Remove unused audio (ADR-0358): a file appears in the folder, as one
    // copied in while the dialog was open; a restore onto it conflicts.
    void add_unused_media(const UnusedMediaEntry& entry) { cfg_.unused_media.push_back(entry); }
    const MissingMedia& missing() const { return missing_; }
    // Restore from autosave (ADR-0303): an autosave of `file` newer than it,
    // `bytes` as a Load carries them, written at `saved_at_ms` (Unix ms). A
    // Load of `file` with restore opens these bytes and replies saved_at_ms;
    // without one scripted the file's bytes open and the reply says 0. The
    // fake reads no file: the pair (the Load's bytes, these) stands in for
    // the saved file and its autosave on disk.
    void set_autosave(const std::string& file, std::string bytes, uint64_t saved_at_ms);
    // DiscardAutosave requests the fake carried out; each set the session
    // file's autosave aside and reopened the file's bytes.
    uint32_t autosaves_discarded() const { return autosaves_discarded_; }
    // The Mix Assistant (fake_engine_mix_assist.cpp, ADR-0307), with
    // Config::capabilities holding kCapabilityMixAssist. The fake plans and
    // measures nothing: mix.plan.propose answers the scripted plan (Failed
    // "session is empty" without one) and records its scope; mix.features
    // answers the scripted JSON; mix.plan.apply is refused with
    // kMixPlanStale unless its revision is the scripted plan's, and an
    // accepted one is recorded, not applied to the document.
    void set_mix_plan(MixPlanReply plan) { mix_plan_ = std::move(plan); mix_planned_ = true; }
    void set_mix_features(std::string json) { mix_features_ = std::move(json); }
    const std::vector<MixPlanScope>& mix_plan_scopes() const { return mix_plan_scopes_; }
    const std::vector<std::string>& mix_plan_styles() const { return mix_plan_styles_; }
    // mix.refx.register (ADR-0349): every style the interface registered.
    const std::vector<RefStyleRegistration>& ref_styles() const { return ref_styles_; }
    const std::vector<MixPlanApply>& mix_plan_applied() const { return mix_plan_applied_; }
    // mix.plan.ab (ADR-0347), with kCapabilityMixAbMatch beside
    // kCapabilityMixAssist: refused with kMixPlanStale unless its revision
    // is the scripted plan's; side B answers the scripted trim (matched),
    // side A trim 0. Each accepted request is recorded; nothing is heard.
    void set_mix_ab_trim_cdb(int32_t cdb) { mix_ab_trim_cdb_ = cdb; }
    const std::vector<MixPlanAb>& mix_plan_abs() const { return mix_plan_abs_; }
    // The session's saved file, as a restore Load or a Load of a file left
    // it; empty for a new or untitled session.
    const std::string& saved_file() const { return saved_file_; }
    // The options of the last mix.bounce it accepted (preroll included, ADR-0302).
    const BounceOptions& last_bounce() const { return last_bounce_; }
    // ADR-0306, with Config::capabilities holding kCapabilityBounceDropouts:
    // the dropouts the next mix.bounce meets, `count` exact and `at` the
    // positions kept. Its end is then what bounce_finish() says, the path
    // under kFakeSessionDir; stems ignore it.
    void set_bounce_dropouts(uint32_t count, std::vector<BounceDropout> at) {
        bounce_dropout_count_ = count;
        bounce_dropouts_ = std::move(at);
    }
    // What the next mix.bounce that keeps a file says it measured.
    void set_bounce_measure(const BounceMeasure& measure) { bounce_measure_ = measure; }
    static constexpr const char* kFakeSessionDir = "/fake/Sessions/Untitled";
    // Every RelinkSource the fake applied, in order: source id and path.
    // Refused while a take records, with missing_media_relink_recording().
    const std::vector<std::pair<model::Id, std::string>>& relink_log() const {
        return relink_log_;
    }
    // The engine's own document, read-only: what a test checks a mix field
    // the state block does not carry (solo, solo safe) against, rather than
    // the interface's replica of it.
    const model::Snapshot& document() const;
    // A send's level or an aux's gain, linear, ridden by ParameterChange
    // (SendLevel, AuxGain) since the faders were last applied from the
    // document; -1 if it was not ridden.
    float live_level(model::Id id) const;
    // The session folder take `take` was recorded in: the one active when
    // it started. Empty for a take not recorded, or recorded with no
    // folder announced.
    std::string take_folder(int32_t take) const;
    // The active session folder, as SessionFolder last said it.
    const std::string& folder() const { return folder_; }

    // Plug-in editors (ADR-0088, protocol 73; fake_engine_editors.cpp). An
    // open of an insert's editor goes straight to Open. Scripted: the next
    // open of `insert` fails with the host's `reason` (an LV2 UI, no
    // display), or stays Opening until finish_editor_open().
    void script_editor_open_failure(uint64_t insert, std::string reason);
    void hold_editor_open(uint64_t insert);
    void finish_editor_open(uint64_t insert);
    // The host of the chain on track `track` (its index) stopped or crashed:
    // each of its editors reports Closed with `why`.
    void script_editor_host_stopped(uint32_t track, const std::string& why);
    // Opens of an editor already Opening or Open: raised, never a second one.
    uint32_t editor_raises() const { return editor_raises_; }
    PluginEditorStatus editor_status(uint64_t insert) const;

private:
    uint64_t now() const;
    bool alive() const;
    void handle(const std::string& bytes);
    bool command(const CommandRequest& r, std::string& why);
    bool elastic(const CommandRequest& r, std::string& why);
    void reply(uint64_t seq, DispatchResult result, std::string message,
               uint64_t restored_from_autosave_at = 0);
    void broadcast(const ModelUpdate& u);
    // A model update, a Snapshot as its header, parts and window.
    void broadcast(const model::ReplicationUpdate& u);
    // Frames, both ways, as the socket will carry them (api/wire.h).
    static void queue(std::deque<std::string>& q, const std::string& message);
    static std::string take_file(int32_t take);
    void check_take();
    uint64_t playhead() const;
    void send_catalog();
    bool plugin_change(const PluginParameterChange& c, std::string& why);
    // One standing PluginFault per active insert that is down or missing,
    // and a clear for each that no longer is; with `reset` (another session
    // opened), every standing one is cleared first.
    void refresh_faults(bool reset);
    // SetInsertParams for what the insert's editor moved and the document
    // does not hold yet.
    void record_editor_values(uint64_t insert);
    bool flush_plugin_state(const std::string& which, std::string& why);
    // ModelAction::Save: true once the session file is in place.
    bool save(const std::string& op, std::string& why);
    // ModelAction::SaveAs: true once the new folder holds the session.
    bool save_as(const std::string& op, std::string& why);
    // The sequence files `bytes` names, then the session file at `path`.
    bool write_session(const std::string& path, const std::string& bytes, std::string& why);
    // An operation the engine makes itself (op_codec bytes), applied and
    // sent to the replica.
    bool apply_own(const std::string& op, std::string& why);
    void insert_fields(TrackFields* tracks, uint32_t count, TransportFields& tf) const;
    // As engine/control's PlaybackController::apply_mix: the document's
    // faders onto the published tracks, track i being the document's i-th.
    void apply_mix();
    // As the engine: no arm left on a track that may not be armed (MIDI,
    // record-safe), and when a take has just ended, the arms it kept are
    // judged again (PlaybackController::follow_take_end).
    void disarm_unarmable();
    void follow_take_end();
    // As engine/control (ADR-0023 §5): a member adding a track past the
    // engine's count, or deleting or moving an armed track during a take;
    // and an undo or redo that would do the second. Empty otherwise.
    std::string structure_refusal(const model::Snapshot& at, const model::MemberRef& member) const;
    std::string step_refusal(bool undo) const;
    // As engine/control (ADR-0026 §4): no track chooses another playlist
    // while a take starts or closes, nor an armed one while it records.
    std::string playlist_refusal(const model::EditState& now,
                                 const std::vector<model::Id>& changed) const;
    // A take about to start or held closing: every structure change waits.
    std::string structure_lock() const;
    // Outside a take, each arm stays with its document track (§4).
    void carry_arms(const std::vector<model::Id>& before, const std::vector<model::Id>& after);

    Config cfg_;
    Hello hello_;
    StateBlockMemory block_;
    StateWriter writer_;
    StateView view_;
    std::unique_ptr<model::Document> document_;
    std::unique_ptr<model::PresetSteps> preset_steps_;  // ADR-0393
    // A Load in parts (protocol 10): the parts so far, and why one was
    // refused, which the Load that follows is refused with.
    std::unique_ptr<model::LoadParts> load_parts_;
    std::string load_refused_;

    std::deque<std::string> inbound_;    // frames
    std::deque<std::string> outbound_;   // frames
    wire::Reassembler engine_side_;
    wire::Reassembler client_side_;
    uint64_t seq_ = 0;
    bool connected_ = false;
    bool dead_ = false;
    uint64_t death_ns_ = UINT64_MAX;

    TransportState mode_ = TransportState::Stopped;
    bool was_recording_ = false;
    // Where the playhead was when the transport last started or stopped,
    // and when that was.
    uint64_t position_ = 0;
    uint64_t moved_ns_ = 0;
    int32_t take_ = 1;
    std::vector<bool> armed_;
    bool hold_closing_ = false;
    int closing_take_ = 0;      // a take held closing, or 0
    bool hold_record_ = false;
    bool record_requested_ = false;
    // Pro Tools' record-ready: Play starts the take (kTransportRecordReady).
    bool record_ready_ = false;
    double varispeed_ = 1.0;
    std::vector<std::string> planned_;
    std::vector<PlannedCall> planned_log_;
    bool elastic_ = false;
    std::vector<ElasticRequest> elastic_log_;
    std::vector<float> gain_;
    std::map<model::Id, float> rides_;
    std::vector<bool> muted_;
    // In Input mode: the document's, on an audio track only, as the real
    // engine's PlaybackController::apply_monitoring.
    std::vector<bool> input_monitor_;
    // Engine tracks a MIDI or instrument track sits on: no audio reaches
    // them in this version, as on the real engine (ADR-0014 M-1).
    std::vector<bool> silent_;
    uint32_t silent_said_ = 0;
    std::vector<float> scripted_;
    std::vector<uint32_t> clips_;
    uint32_t health_ = 0;
    // TransportFlag: the click and count-off toggles. The fake counts off
    // nothing; a take starts at once.
    uint32_t transport_flags_ = 0;
    uint32_t playback_misses_ = 0;
    // Negative: unscripted, and the loudest unmuted track stands in for it.
    float bus_peaks_[kBusPeakSides] = {-1.0f, -1.0f};
    bool fail_takes_ = false;
    std::string save_failure_;
    bool save_as_copying_ = false;
    uint32_t saves_ = 0;
    int32_t failed_take_ = 0;     // the take TakeFailed was said for
    bool take_failed_shown_ = false;
    bool inputs_connected_ = true;
    uint32_t xruns_ = 0;
    uint32_t clock_steps_ = 0;
    uint32_t overruns_ = 0;
    uint64_t start_ns_ = 0;
    uint64_t last_publish_ns_ = 0;

    uint64_t catalog_generation_ = 1;
    TelemetryThrottle telemetry_throttle_;
    std::map<std::string, uint32_t> plugin_latency_;   // by catalog id
    std::map<uint64_t, uint32_t> touches_unmapped_;    // scripted, by insert id
    std::map<uint32_t, uint32_t> touches_lost_;        // scripted, by track
    std::map<uint64_t, std::string> faults_;           // scripted, by insert id
    std::map<uint64_t, std::string> said_faults_;      // standing, as sent
    std::map<uint64_t, uint32_t> misses_;              // by insert id
    std::map<uint64_t, std::map<std::string, float>> plugin_values_;
    // Moved in an editor, not yet in the document.
    std::map<uint64_t, std::map<std::string, float>> editor_moved_;
    struct ScriptedState {
        std::string sha256;
        uint64_t bytes = 0;
    };
    std::map<uint64_t, ScriptedState> plugin_state_;
    // Scripted orphans, and the ones the standing offer holds.
    std::vector<RecoveredTake> recovered_;
    std::vector<RecoveredTake> offered_;
    bool offer_standing_ = false;
    void offer_recovered();
    void withdraw_recovered();
    bool place_recovered(std::string& why);
    // ModelAction::Load, as engine/control's: false, with `why`, and the
    // session as it was.
    bool load(const std::string& op, std::string& why);
    // The active session folder, and the folder of every take recorded.
    std::string folder_;
    bool folder_untitled_ = false;
    std::map<int32_t, std::string> take_folders_;
    void announce_folder();
    // Save's first step for an untitled folder, as engine/control's
    // ActiveFolder::rename(): false, with `why`, when it is refused.
    bool name_folder(const std::string& file, std::string& why);
    // The round trip and the scripted probe.
    uint32_t latency_ = 0;
    LatencySource latency_source_ = LatencySource::None;
    LatencyStatus latency_status_ = LatencyStatus::Idle;
    std::string latency_text_;
    bool bounce_running_ = false;
    uint32_t bounce_age_ = 0;
    std::string bounce_event_;
    // Set while the export running is mix.stems: its Done names the folder.
    std::string stems_folder_;
    uint64_t stems_files_ = 0;
    BounceFile bounce_file_ = BounceFile::Bwf;
    BounceOptions last_bounce_;
    uint32_t bounce_dropout_count_ = 0;
    std::vector<BounceDropout> bounce_dropouts_;
    void announce_bounce(uint32_t state, uint32_t permille, const std::string& text);
    void check_bounce();
    bool render_running_ = false;
    uint32_t render_age_ = 0;
    uint64_t render_track_ = 0;
    std::string render_event_;
    void announce_render(uint32_t state, uint32_t permille, const std::string& text);
    // Editors not Closed, by insert id, each with its standing event.
    struct FakeEditor {
        PluginEditorState state;
        std::string event;
    };
    std::map<uint64_t, FakeEditor> editors_;
    std::map<uint64_t, std::string> editor_failures_;
    std::set<uint64_t> editor_holds_;
    uint32_t editor_raises_ = 0;
    bool editor_command(const CommandRequest& r, std::string& why);
    // audio.device.list and .select (fake_engine_devices.cpp, ADR-0248).
    bool audio_device_command(const CommandRequest& r, std::string& why);
    BounceMeasure bounce_measure_;
    bool audio_output_command(const CommandRequest& r, std::string& why);
    std::string audio_output_;
    std::string audio_device_;
    std::string audio_device_refused_;
    // loop.preview.start and .stop (fake_engine_loop_preview.cpp, ADR-0260).
    bool loop_preview_enabled_ = false;
    bool loop_preview_command(const CommandRequest& r, std::string& why);
    // A take started: the preview ends Recording.
    void loop_preview_meets_take();
    void end_loop_preview(LoopPreviewEnd why);
    std::map<std::string, uint32_t> loop_files_;
    std::string loop_preview_;
    // engine.rate.switch (fake_engine_rate.cpp, ADR-0270), with
    // Config::capabilities holding kCapabilityEngineRate. The real engine
    // restarts at the rate; the fake stands for the engine that comes back:
    // Hello's rate and an empty Untitled document at it.
    bool rate_switch_enabled_ = false;
    bool stereo_combine_enabled_ = false;
    uint32_t rate_switches_ = 0;
    bool rate_switch_command(const CommandRequest& r, std::string& why);

public:
    // Rate switches that moved the rate.
    uint32_t rate_switches() const { return rate_switches_; }

private:
    void set_editor(uint64_t insert, const PluginEditorAddress& at, PluginEditorStatus state,
                    std::string reason);
    // After a model change: an editor whose insert left the document is
    // Closed; a session opened closes all of them.
    void follow_editors(bool opened);
    void replay_editors();
    void check_render();
    bool consolidate_running_ = false;
    bool consolidate_batch_enabled_ = false;
    std::vector<ConsolidateArgument> consolidate_log_;
    uint32_t consolidate_age_ = 0;
    uint64_t consolidate_track_ = 0;
    std::string consolidate_event_;
    bool measuring_ = false;
    bool cancel_asked_ = false;
    uint32_t measure_output_ = 0;
    uint32_t measure_input_ = 0;
    uint64_t measure_start_ns_ = 0;
    uint32_t pings_said_ = 0;
    void announce_latency();
    void announce_consolidate(uint32_t state, uint32_t permille);
    void check_consolidate();
    void check_latency();
    bool latency_command(const CommandRequest& r, std::string& why);
    // sync.ltc.set (ADR-0124, protocol 97): the engine's checks and words;
    // the fake hears no LTC, so a chase says no signal and a generator
    // stopped. The event stands from connect().
    LtcSyncReport ltc_;
    bool ltc_command(const CommandRequest& r, std::string& why);
    // Missing media (fake_engine_missing.cpp, ADR-0301).
    MissingMedia missing_;
    std::vector<std::pair<model::Id, std::string>> relink_log_;
    void replay_missing();
    std::string relink_refusal(const model::MemberRef& member) const;
    void note_relinks(const model::Operation& op);
    // Restore from autosave (fake_engine_autosave.cpp, ADR-0303).
    struct ScriptedAutosave {
        std::string bytes;
        uint64_t saved_at_ms = 0;
    };
    std::map<std::string, ScriptedAutosave> autosaves_;   // by session file
    std::string saved_file_;
    std::string saved_bytes_;
    std::string opening_file_;   // what the Load in hand would leave saved
    std::string opening_bytes_;
    uint32_t autosaves_discarded_ = 0;
    // A Load's op as load() takes it: the restore prefix resolved to the
    // bytes that open, `restored_at` the autosave's time or 0.
    bool restore_op(const std::string& op, std::string& plain, uint64_t& restored_at,
                    std::string& why);
    // After a Load or DiscardAutosave opened: the saved file it left.
    void note_opened();
    bool discard_autosave(std::string& why);
    bool mix_assist_enabled_ = false;
    bool mix_ab_enabled_ = false;
    int32_t mix_ab_trim_cdb_ = 0;
    std::vector<MixPlanAb> mix_plan_abs_;
    bool mix_planned_ = false;
    MixPlanReply mix_plan_;
    std::string mix_features_;
    std::vector<MixPlanScope> mix_plan_scopes_;
    std::vector<std::string> mix_plan_styles_;
    std::vector<RefStyleRegistration> ref_styles_;
    std::vector<MixPlanApply> mix_plan_applied_;
    // Ok with `text` as the reply's message, or false with `text` the reason.
    bool mix_assist_command(const CommandRequest& r, std::string& text);
    // about.get (fake_engine_about.cpp, ADR-0343), with Config::capabilities
    // holding kCapabilityAbout.
    bool about_enabled_ = false;
    bool about_command(const CommandRequest& r, std::string& text) const;
    // plugin.file.set and plugin.file.get (fake_engine_files.cpp, ADR-0345),
    // with Config::capabilities holding kCapabilityPluginFiles.
    bool files_enabled_ = false;
    bool files_command(const CommandRequest& r, std::string& text);
    // loudness.monitor.source and .reset (fake_engine_loudness.cpp,
    // ADR-0354): the tap's source, and each publish's scope pairs and
    // readings.
    MonitorSourceKind tap_kind_ = MonitorSourceKind::Off;
    uint32_t tap_id_ = 0;
    std::unique_ptr<FakeScopeWriter> scope_writer_;
    bool loudness_command(const CommandRequest& r, std::string& why);
    void publish_loudness_tap(uint64_t t0_ns, uint64_t t1_ns);
    // balance.analysis.set and .reset (fake_engine_balance.cpp, ADR-0419).
    bool balance_on_ = false;
    uint32_t balance_generation_ = 1;
    bool balance_command(const CommandRequest& r, std::string& why);
    // session.unused.* and session.trash.* (fake_engine_unused_media.cpp,
    // ADR-0358). A token holds while the model revision is the one scanned
    // and no take started since.
    struct FakeTrashBatch {
        std::string name;
        uint64_t created_ms = 0;
        std::vector<UnusedMediaEntry> entries;
    };
    bool unused_media_enabled_ = false;
    uint64_t unused_tokens_made_ = 0;
    UnusedMediaReport unused_report_;   // token 0: none standing
    uint64_t unused_token_revision_ = 0;
    int32_t unused_token_take_ = 0;
    std::vector<FakeTrashBatch> trash_;
    uint64_t trash_batches_made_ = 0;
    static bool is_unused_media_command(const std::string& command);
    bool unused_media_command(const CommandRequest& r, std::string& text);
    bool scan_unused(std::string& text);
    bool unused_page(const std::string& argument, std::string& text);
    bool unused_token_holds(uint64_t token) const;
    bool remove_unused(const std::string& argument, std::string& text);
    bool restore_trash(const std::string& batch, std::string& text);
    bool purge_trash(const std::string& argument, std::string& text);
    std::string trash_list_text() const;
};

}  // namespace sonora::api::testing

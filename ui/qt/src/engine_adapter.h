// SPDX-License-Identifier: GPL-3.0-or-later
//
// THE SEAM. Everything the Qt interface knows about the engine passes through
// this one interface. Since M4 its one implementation is ControlAdapter
// (control_adapter.h), which forwards every call to ADR-0007 §4.1's
// api::EngineControl and api::StateView:
//
//   here                        is
//   ------------------------    -------------------------------------------
//   EngineInfo                  api::Hello
//   EngineAdapter::connect      EngineControl::connect (version check)
//   EngineAdapter::send         EngineControl::send(CommandRequest)
//   EngineAdapter::poll         EngineControl::poll (replies)
//   EngineAdapter::take_events  EngineControl::poll (events, kept until taken)
//   EngineAdapter::frame        StateView::frame      (one publish)
//   EngineAdapter::take_peak    StateView::take_peak  (per-reader cursor)
//   EngineAdapter::take_post_peak  StateView::take_post_peak
//   EngineAdapter::engine_alive StateView::engine_alive (heartbeat)
//   EngineAdapter::send_track_param
//                               EngineControl::send(ParameterChange), Gain or Pan
//   EngineAdapter::send_plugin_parameter
//                               EngineControl::send(PluginParameterChange)
//   EngineAdapter::take_catalog EngineControl::poll (PluginCatalog, the latest)
//
// It stays as a narrow seam rather than handing api::EngineControl to the
// shell, so the shell's tests can record routing (tests/recording_adapter.h)
// without an engine of any kind.
//
// Rules:
//
//   - Nothing in ui/qt outside ShellModel and main.cpp holds an
//     EngineAdapter. The meters, the key router and QML never see it.
//   - No type here carries a Qt type.
//   - Nothing may be added here that §4.1 does not have. A field the UI
//     wants and §4.1 lacks is a contract request to the rt-engineer (§6),
//     not a line in this file.
//
// Nothing here is reachable from the audio thread: it is another process.
// Every call is made from the GUI thread and must not block it.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "loudness/monitor_types.h"
#include "sonora/api/messages.h"
#include "sonora/command.h"

namespace sonora::ui {

// api::Hello, less the version fields: there is no wire here to mismatch.
struct EngineInfo {
    uint32_t sample_rate = 0;
    uint32_t buffer_frames = 0;
    uint32_t track_count = 0;
    // The device channels the engine opened, in and out (Hello, protocol 68):
    // what I/O Setup lists and an output path may name. 0: not said.
    uint32_t input_count = 0;
    uint32_t output_count = 0;
    // The device's name for each output (Hello::output_names, protocol 96),
    // re-read when the device changes; "" where it gives none.
    std::vector<std::string> output_names;
    // The device in use as the AudioDevices event names it ("" while none
    // runs), for the channel labels of an interface we know (channel_names.h).
    std::string device;
    // What the engine has handlers for. Feeds KeyMap::ensure_essentials()
    // together with the interface's own registry, as §5 says.
    //
    // All four are read again from each new connection's Hello, as a
    // restarted engine may be another build, on another interface: ShellModel
    // hands a changed command list to the key router and resizes what it
    // sized from the format and track count (engineFormatChanged); MixModel
    // asks for the track count when it uses it.
    std::vector<std::string> implemented_commands;
    // api::Hello::capabilities: what the engine does beyond the command ids,
    // read again with the rest.
    std::vector<std::string> capabilities;
};

// The engine's TransportState, spelled again because ui/ may not include
// engine/ (ADR-0007 §1). §4.1's TransportFields carries the same three.
enum class TransportMode { Stopped, Rolling, Recording };

// Health flags from §4.1's EngineStateBlock::health_flags.
enum HealthFlag : uint32_t {
    kHealthServerGone = 1u << 0,
    kHealthNoInputs = 1u << 1,
    kHealthTakeFailed = 1u << 2,
    // Layout 2: this engine hosts no plugin, so every insert is down.
    kHealthPluginsDisabled = 1u << 3,
};

// api::InsertFlag, spelled again: one insert slot of a track as the state
// block's layout 2 publishes it.
enum InsertSlotFlag : uint32_t {
    kSlotPresent = 1u << 0,
    kSlotActive = 1u << 1,
    kSlotBypassed = 1u << 2,
    kSlotRunning = 1u << 3,
    kSlotRestarting = 1u << 4,
    kSlotFaulted = 1u << 5,
    kSlotMissing = 1u << 6,
};

// Pro Tools' A to J. api::kInsertSlots and model::kInsertSlots are the same
// number; control_adapter.cpp asserts it.
constexpr uint32_t kInsertSlotCount = 10;

struct InsertSlotSnapshot {
    uint32_t flags = 0;            // InsertSlotFlag
    uint32_t latency_frames = 0;   // the insert's own, as its host reports it
    uint32_t touches_unmapped = 0; // layout 9: touches the session could not map; only rises
};

struct TransportSnapshot {
    TransportMode state = TransportMode::Stopped;
    uint64_t playhead_frames = 0;
    int32_t take = 0;          // the take that is open, or the next one
    uint32_t xruns = 0;
    uint32_t health_flags = 0;
    // How many capture inputs are connected, in order from input 1: the
    // inputs I/O Setup lists (§4.1's inputs_connected).
    uint32_t inputs_connected = 0;
    // Layout 2: the delay compensation the playing plan applies, and how far
    // short of what the inserts need it falls when clamped at its maximum.
    uint32_t compensation_frames = 0;
    uint32_t compensation_shortfall_frames = 0;
    // Layout 4 (ADR-0020): the click and count-off switches, and a count-off
    // running now.
    bool click = false;
    bool count_off = false;
    bool counting_off = false;
    // Layout 5 (ADR-0009, update of 2026-11-01): a locate held back for its
    // window, and the playback blocks the disk thread did not have ready.
    bool locating = false;
    // Layout 6 (record-ready): Pro Tools' Record armed the take and Play
    // starts it. Blinks the Record button; the state is Stopped meanwhile.
    bool record_ready = false;
    // Layout 16 (ADR-0394): the monitor section's mute, dim and mono, and
    // monitored inputs heard directly.
    bool monitor_mute = false;
    bool monitor_dim = false;
    bool monitor_mono = false;
    bool low_latency = false;
    uint32_t playback_misses = 0;   // only rises
    // Update 2026-10-12 item 3: a seqlock read that ran out of retries. The
    // interface shows it as stale for that tick rather than spinning.
    bool stale = false;
};

struct TrackSnapshot {
    bool armed = false;
    bool muted = false;
    uint32_t overruns = 0;
    // Layout 2: the insert chain's latency, its IPC block included; 0 when
    // no insert on the track runs.
    uint32_t latency_frames = 0;
    std::array<InsertSlotSnapshot, kInsertSlotCount> inserts{};   // slot A first
    uint32_t touches_lost = 0;   // layout 9: touches the track's host lost; only rises
    // Layout 15 (ADR-0367): an insert makes this mono track stereo.
    bool stereo_out = false;
};

// The master's loudness as last published (state block layout 8, protocol
// 42): LUFS and dBTP, -200 for none yet. `nonfinite` counts samples the
// meter replaced since its reset, so a strip can say it measured a fault.
struct LoudnessReading {
    float momentary = -200.0f;
    float short_term = -200.0f;
    float max_momentary = -200.0f;
    float max_short_term = -200.0f;
    float integrated = -200.0f;
    float range_lu = 0.0f;
    float true_peak_max_db = -200.0f;
    uint32_t nonfinite = 0;
    float correlation = 2.0f;      // none yet
    float balance_lr_db = 0.0f;
    float balance_ms_db = -200.0f; // none yet
};

// An aux return's or the Master's insert chain (state block layout 10,
// ADR-0244): its slots and its latency, as a track's.
struct ChainSnapshot {
    uint32_t latency_frames = 0;
    std::array<InsertSlotSnapshot, kInsertSlotCount> inserts{};   // slot A first
};

// StateView::frame: the transport, every track, every aux return and the
// Master's chain from one publish.
struct EngineFrame {
    LoudnessReading master_loudness;
    // The monitor tap's readings (state layout 14, ADR-0354): the same fields
    // for the one strip SetLoudnessMonitorSource chose; "none yet" while Off.
    LoudnessReading monitor_tap;
    TransportSnapshot transport;
    std::vector<TrackSnapshot> tracks;   // info().track_count entries
    std::vector<ChainSnapshot> buses;    // the engine's buses, the document's order
    ChainSnapshot master;
};

// api::EventKind, spelled again for the same reason as TransportMode.
enum class EngineEventKind {
    Notice,
    InputsMissing,
    TakeFailed,
    Fatal,
    PluginFault,
    RecoveryOffer,
    SessionFolder,
    Latency,
    Consolidate,   // protocol 52: take = progress in thousandths, insert = the track, flags = api::kConsolidate*
    Bounce,
    Render,
    // Protocol 73 (ADR-0088): an insert's own editor changed state; take =
    // the slot, insert = the insert, flags = api::PluginEditorStatus, track =
    // the track's index, text = the reason of a Failed or of a Closed the
    // engine caused.
    PluginEditor,
    // Protocol 88 (ADR-0260): a loop preview stopped sounding; flags = the
    // api::LoopPreviewEnd, text = the file.
    LoopPreviewEnded,
    // Protocol 79 (ADR-0124): LTC sync's settings and status, for the Sync
    // window (api/ltc_sync.h); ControlAdapter's LTC sink reads the raw event.
    LtcSync,
};

// api::EngineEvent: a discrete fact, in the order the engine said it.
struct EngineEvent {
    EngineEventKind kind = EngineEventKind::Notice;
    uint64_t take = 0;    // TakeFailed: the take it is about; RecoveryOffer: how many takes;
                          // Latency: L in frames; Bounce: the fraction in thousandths
    uint64_t insert = 0;  // PluginFault: the insert's model id; Latency: the probe's outputs;
                          // Bounce: the frames in the file once Done
    std::string text;     // InputsMissing, TakeFailed, PluginFault, RecoveryOffer: empty clears it;
                          // SessionFolder: the folder; Latency: the probe's words
    uint32_t flags = 0;   // SessionFolder: api::kFolder* bits; Latency: api::latency_flags();
                          // Bounce: an api::BounceState
    int32_t track = -1;   // PluginEditor: the track's index; -1 for the others
};

// api::CommandReply.
struct CommandOutcome {
    uint64_t seq = 0;
    std::string command;  // carried back so the status line can name it
    DispatchResult result = DispatchResult::Ok;
    std::string message;  // the handler's reason when result is Failed
    // The answer to a live parameter (a fader ride, a plugin parameter), not
    // to a command: its Ok confirms one step of a gesture, so it must not
    // clear what the status line is saying -- the refusal at a ride's end
    // among others.
    bool live = false;
};

class EngineAdapter {
public:
    virtual ~EngineAdapter() = default;

    // Fails loudly with a reason the interface puts on screen.
    virtual bool connect(std::string& error) = 0;
    virtual const EngineInfo& info() const = 0;

    // Queues an Engine-domain command and returns its seq. Never blocks; the
    // result arrives through poll().
    virtual uint64_t send(const std::string& command, const CommandContext& ctx) = 0;
    virtual void poll(std::vector<CommandOutcome>& replies) = 0;
    // Appends the events poll() has received since the last call, oldest
    // first. They are held until taken, however many polls that is, so a
    // failed take or a fatal backend is never dropped between two reads.
    virtual void take_events(std::vector<EngineEvent>& out) = 0;

    // One consistent read of the state block. `out.tracks` is resized to
    // the track count; a caller that keeps its frame allocates once.
    virtual void frame(EngineFrame& out) const = 0;
    // Linear peak, the maximum since *this reader's* previous call, so no
    // peak between two ticks is lost and no other reader's is stolen.
    virtual float take_peak(uint32_t index) = 0;
    // The same for the monitor bus, side 0 left and 1 right, each with a
    // cursor of its own.
    virtual float take_bus_peak(uint32_t side) = 0;
    // Post-fader peak of a track, side 0 left and 1 right, each with its own
    // cursor (state layout 8). Not pure: fakes that predate it keep building,
    // and read 0 here, which only a post-fader meter on such a fake shows.
    virtual float take_post_peak(uint32_t index, uint32_t side) {
        (void)index;
        (void)side;
        return 0.0f;
    }
    // An aux return's post-fader peak (state layout 10, ADR-0244), by engine
    // bus, side 0 left and 1 right, a cursor each. Not pure, as above.
    virtual float take_aux_peak(uint32_t bus, uint32_t side) {
        (void)bus;
        (void)side;
        return 0.0f;
    }
    // False when the heartbeat has stalled. The interface then shows meters
    // as "no data" rather than frozen values (§3).
    virtual bool engine_alive(uint64_t now_ns) const = 0;
    // Why there is no link to the engine, in words for the engine-gone
    // banner: a refused version, a closed socket. Empty while the link is up
    // or when the backend cannot say (an engine in this process has no link
    // to lose).
    virtual std::string link_error() const { return {}; }

    // A fader or pan being ridden: engine track `track`'s gain (linear
    // 0 .. 4) or pan (-1 .. 1). Heard at once and not saved; the end of the
    // ride is saved with the model's SetMix (mix_model.h). `gesture` is the
    // touch, a move or the release of the hand (ADR-0027 section 3): the
    // engine's Touch, Latch and Write modes follow it. Never blocks; a
    // refusal comes back through poll() as a command's does.
    virtual uint64_t send_track_param(uint32_t track, api::ParamId param, float value,
                                      api::Gesture gesture) = 0;

    // AS Loudness (ADR-0354, protocol 120): which strip the engine's one
    // monitor tap listens to, and a reset of its gates. The sequence number,
    // 0 when the command was not sent (an adapter without the command).
    virtual uint64_t send_monitor_source(MonitorKind /*kind*/, uint64_t /*strip_id*/) { return 0; }
    virtual uint64_t send_monitor_reset() { return 0; }
    // The latest pairs of the scope ring and its header; false without a ring.
    virtual bool read_scope(ScopeCopy& /*out*/) const { return false; }

    // A send's level or an aux bus's gain being ridden (ADR-0022 update of
    // 2026-10-31): the model id of the send (api::ParamId::SendLevel) or of
    // the bus (AuxGain), linear 0 .. 4. Heard at once and not saved; the
    // release is saved with SetSendMix or SetBusMix. Never blocks.
    virtual uint64_t send_send_level(uint64_t send, float linear) = 0;
    // Touch and Release hold an aux return off its volume lane while it is
    // ridden (ADR-0027 §10); Move is a step.
    virtual uint64_t send_aux_gain(uint64_t bus, float linear,
                                   api::Gesture gesture = api::Gesture::Move) = 0;

    // A plugin parameter moving (ADR-0012 §8): a drag in the generic
    // parameter panel, by insert id and stable key. Never blocks; a refusal
    // comes back through poll() as a command's does.
    virtual uint64_t send_plugin_parameter(uint64_t insert, const std::string& key,
                                           float value) = 0;
    // The latest PluginCatalog poll() has received since the last call, if
    // any; each replaces the last. api::PluginCatalog is used as it is, not
    // spelled again: it is plain data, and a field-for-field copy would be a
    // second catalog format to keep in step for nothing.
    virtual bool take_catalog(api::PluginCatalog& out) = 0;
    // The PluginTelemetry frames poll() has received since the last call,
    // oldest first (ADR-0057): gain reduction, levels and curves of the
    // inserts that publish them. Appends to `out`; true when it added any.
    // The engine sends at most 30 a second per insert, so this stays small.
    // An adapter with no source has none.
    virtual bool take_telemetry(std::vector<api::PluginTelemetry>& out) {
        (void)out;
        return false;
    }
};

}  // namespace sonora::ui

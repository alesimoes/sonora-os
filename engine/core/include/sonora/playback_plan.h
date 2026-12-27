// SPDX-License-Identifier: GPL-3.0-or-later
//
// The playback plan: what the audio thread reads to play the timeline
// (brain/specs/timeline-model.md, "The playback plan"; ADR-0009 §4).
//
// engine/control builds it from a model snapshot; engine/core defines its
// layout and executes it. One allocation, every byte written by
// create_plan() before the builder fills it, so no page of it is first
// touched by the audio thread. No pointer into the model, nothing to
// destroy. The structure is immutable once published; the chunk-slot array
// is its one mutable part, written only by the disk reader.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

#include "sonora/device_alignment.h"
#include "sonora/fade_curve.h"
#include "sonora/plan_strip_lanes.h"
#include "sonora/rt.h"

namespace sonora {

// A chunk slot that names no pool buffer: the audio thread plays silence
// there and counts a miss.
constexpr uint32_t kNoChunk = 0xFFFFFFFFu;

// Append-only. A track with an active insert is TrackSource -> InsertChain
// -> TrackFader, the three steps TrackOut fuses (ADR-0012 §7.1). An aux bus
// is AuxSum, its sends summed, -> AuxFader, its return (ADR-0022 §5).
enum class NodeKind : uint8_t {
    TrackOut = 0,
    BusSum = 1,
    HardwareOut = 2,
    TrackSource = 3,
    InsertChain = 4,
    TrackFader = 5,
    AuxSum = 6,
    AuxFader = 7,
    // A hardware output path's sink (ADR-0060): one input edge, the path's
    // return, added into one or two device outputs at PlanNode::hardware_out.
    PathOut = 8,
};

// Whose chain an InsertChain node is (ADR-0244): a track's, with
// PlanNode::track a plan track; an aux return's, with PlanNode::track an
// engine bus; or the Master's.
enum class ChainStrip : uint8_t { Track = 0, Bus = 1, Master = 2 };

// Send slots per strip, A to J: model::kSendSlots (ADR-0022 §2). A send's
// state is at strip * kStripSendSlots + slot, a track's strip its engine
// track, an aux bus's the engine track count plus its engine bus.
constexpr uint32_t kStripSendSlots = 10;
// An edge that is not a send.
constexpr uint32_t kNoSend = 0xFFFFFFFFu;

// An InsertChain node bound to no host channel: the chain passes its input
// through. What every chain is until engine/plugin_client binds one.
constexpr uint32_t kNoChannelSlot = 0xFFFFFFFFu;
// An InsertChain node that plays silence on purpose, with the latency the
// builder gave it: a chain that is down, or starting with the session, or
// with hosting disabled (ADR-0012, amendment of 2026-10-14, item 1 and
// change A). Kept at its last checked latency, a fault realigns nothing.
// Never run; the runner's skip() fades it out. Never a real slot index.
constexpr uint32_t kSilentChannelSlot = 0xFFFFFFFEu;
// A chain whose parameter store, or fade state, the control thread has not
// assigned. Explicit, never 0: index 0 is a real store and a real state.
constexpr uint32_t kNoParamStore = 0xFFFFFFFFu;
constexpr uint32_t kNoNodeState = 0xFFFFFFFFu;
// An edge that runs through no delay line.
constexpr uint32_t kNoDelayLine = 0xFFFFFFFFu;
constexpr uint32_t kNoNode = 0xFFFFFFFFu;

// A region, flattened. A crossfade is two segments that overlap by its
// length, each with its fade set over the overlap: the only place two
// segments of a track overlap. Fades run over [start, fade_in_end) and
// [fade_out_start, end).
struct PlanSegment {
    int64_t start = 0;
    int64_t end = 0;
    int64_t source_offset = 0;   // source frame that plays at `start`
    int64_t fade_in_end = 0;
    int64_t fade_out_start = 0;
    uint32_t source_slot[2] = {0, 0};        // DiskReader source table index
    uint16_t source_channel[2] = {0, 0};
    // Channel c plays source chunk k from chunk_slots[first_chunk_slot[c] +
    // k - first_chunk_index[c]], for chunk_count[c] chunks.
    uint32_t first_chunk_slot[2] = {0, 0};
    uint32_t first_chunk_index[2] = {0, 0};
    uint32_t chunk_count[2] = {0, 0};
    uint16_t channels = 1;
    float gain = 1.0f;                       // linear region gain
    // The clip's gain line: gain_count points (0: a flat clip) at gain_first in
    // PlaybackPlan::auto_points, `at` a SOURCE frame and `value` a LINEAR gain
    // (not dB), multiplied with `gain`.
    uint32_t gain_first = 0;
    uint32_t gain_count = 0;
    FadeCurve fade_in_shape = FadeCurve::Linear;
    FadeCurve fade_out_shape = FadeCurve::Linear;
};

// The parameters a plan carries lanes for (ADR-0027 §2), in
// PlanTrack::auto_first and auto_count. The volume lane is an offset in dB
// on the track's fader (ADR-0373); mute is 0 or 1, changing at a step
// (ADR-0027 §10).
enum PlanAutoParam : uint32_t { kAutoVolume = 0, kAutoPan = 1, kAutoMute = 2, kAutoParams = 3 };

// model::kMinOffsetDb and kMaxOffsetDb; plan_builder_convert.cpp asserts
// they agree.
constexpr float kAutoMinOffsetDb = -168.0f;
constexpr float kAutoMaxOffsetDb = 168.0f;

// One breakpoint, as model::AutomationPoint: the volume's offset in dB, pan
// -1 to +1.
struct PlanAutoPoint {
    int64_t at = 0;
    float value = 0.0f;
};

// A plugin parameter's lane (ADR-0027 §5), listed on its chain's
// InsertChain node. `instance` and `param` name it as ParamEvent does (the
// dense index the host's scan built, or plugin::kBypassParam); its `count`
// points, never 0, are at `first` in PlaybackPlan::auto_points, values
// format-native (ADR-0012 §5.2). The builder resolves ADR-0012's stable
// parameter key to the dense index, so the audio thread never sees a key.
struct PlanPluginLane {
    uint32_t instance = 0;
    uint32_t param = 0;
    uint32_t first = 0;
    uint32_t count = 0;
};

struct PlanTrack {
    uint32_t engine_track = 0;   // index into Session::tracks()
    uint32_t first_segment = 0;  // sorted by start, and by end
    uint32_t segment_count = 0;
    uint16_t channels = 1;
    // ADR-0367: what the track's chain leaves, 0 for `channels`; 2 on a mono
    // track an insert widens, which its fader, its sends after the chain
    // and its output then play stereo (plan_track_out()).
    uint16_t out_channels = 0;
    // Each parameter's lane, in PlaybackPlan::auto_points; count 0: none.
    uint32_t auto_first[kAutoParams] = {0, 0, 0};
    uint32_t auto_count[kAutoParams] = {0, 0, 0};
};

// The graph, in topological order: per track a TrackOut, or TrackSource,
// InsertChain and TrackFader; per aux bus an AuxSum and an AuxFader; then
// one BusSum, one HardwareOut.
struct PlanNode {
    NodeKind kind = NodeKind::TrackOut;
    uint32_t stable_id = 0;          // survives plan swaps
    uint32_t first_input_edge = 0;   // edges are grouped by to_node
    uint32_t input_edge_count = 0;
    uint32_t scratch_buffer = 0;     // stereo, preallocated by the session
    uint32_t track = 0;              // track nodes: index into tracks; aux nodes: engine bus
    // InsertChain only (ADR-0012 §7.1). Indices, never pointers: the slot
    // and the parameter store live in engine/plugin_client's private
    // memory, and a plan names them as they were when it was built.
    uint32_t channel_slot = kNoChannelSlot;
    uint32_t channel_generation = 0;
    // The channel this node's replaces while that one's host lives (ADR-0012,
    // amendment of 2026-11-29): owned by the plan like channel_slot, so the
    // slot stands until every plan naming it either way is retired.
    uint32_t prev_channel_slot = kNoChannelSlot;
    uint32_t prev_channel_generation = 0;
    uint32_t param_store = kNoParamStore;   // auditor A2.5
    // The node's miss fade and ramp state, kept for the chain across plans
    // like a delay line (rt-engineer M5 on PR #45).
    uint32_t node_state = kNoNodeState;
    // The chain's checked latency, IPC block included, as read at build.
    // The audio thread never recomputes alignment from it.
    uint32_t latency_frames = 0;
    // InsertChain only: its lanes, at first_plugin_lane in
    // PlaybackPlan::plugin_lanes; any other node has none.
    uint32_t first_plugin_lane = 0;
    uint32_t plugin_lane_count = 0;
    uint16_t channels = 2;
    // InsertChain only: its side-chain key planes (ADR-0058), `channels` of
    // them when an insert of the chain is keyed, else 0. The key is the
    // node's second input edge, from an AuxSum; a keyed node with one input
    // edge (its key bus is gone) hears a silent key.
    uint16_t key_channels = 0;
    // InsertChain only (ADR-0367): its output planes, 0 for `channels`; 2
    // when an insert widens a mono chain.
    uint16_t out_channels = 0;
    // PathOut only: the device output the left side plays on; the right
    // side plays on the next. A mono path (hardware_width 1) plays the fold
    // of both sides on hardware_out alone (ADR-0273).
    uint16_t hardware_out = 0;
    uint8_t hardware_width = 2;
    // AuxFader only: a mono path on one side of Main (MixLayout::main_out)
    // folds its return, as a mono PathOut does, onto that side alone: 1
    // left, 2 right, 0 no fold.
    uint8_t main_side = 0;
    // The node's level (ADR-0063 §1): its longest path from a source. Every
    // input edge comes from a lower level, so the nodes of one level are
    // independent of each other. 0 until the builder's level pass sets it.
    uint16_t level = 0;
    // InsertChain only: whose chain it is (ADR-0244).
    ChainStrip strip = ChainStrip::Track;
    // The model track id (a bus's, or model::kMasterChain), for the control
    // thread; the audio thread never reads it.
    uint64_t chain_id = 0;
};

// from_node's output feeds to_node's input, `delay_frames` late: plugin
// delay compensation (ADR-0012 §7.3). The delay line's contents live in
// engine/core, outside the plan, at `delay_line` (kNoDelayLine: none),
// which the builder keeps the same for the same pair of stable ids across
// plans, so a swap never restarts a delay from silence. The session resets
// a line it finds serving a different pair, so a reassigned line never
// plays another edge's past.
//
// A send (ADR-0022 §5) is an edge from its strip's pre-fader node into an
// AuxSum, scaled by the send's ramped coefficient before its delay line.
struct PlanEdge {
    uint32_t from_node = 0;
    uint32_t to_node = 0;
    uint32_t delay_frames = 0;
    uint32_t delay_line = 0;
    uint32_t send = kNoSend;
};

// One tempo entry's beats, for the click (ADR-0020 §1). Beat j is at frame
// at + round((first_tick + j * beat_ticks) * den / num), halves up: what
// model::MusicalMap::frame_at() gives for that beat's tick, with this
// entry's exact ticks per frame num / den. The audio thread computes it in
// 64-bit steps (click_beat_frame()), so it never needs the map.
struct ClickSegment {
    int64_t at = 0;              // the entry's frame
    int64_t first_frame = 0;     // beat 0's
    uint64_t first_tick = 0;     // beat 0's tick less the entry's
    uint64_t beat_ticks = 0;
    uint64_t num = 0;
    uint64_t den = 0;
    uint64_t beats = 0;          // the entry's, before the next entry's tick
    uint32_t beats_per_bar = 0;
    uint32_t first_beat = 0;     // beat 0's place in its bar; 0 is a downbeat
};

// One engine track's mix as a plan places the document's tracks after a
// change of their order or set (ADR-0023 §4). The values Track's atomics
// will hold once the control thread has caught up with the plan.
struct PlanTrackMix {
    float gain = 1.0f;   // linear
    float pan = 0.0f;
    bool mute = false;
    bool solo = false;
    bool solo_safe = false;
    bool armed = false;
    uint8_t monitor = 0;   // Track::Monitor
    uint32_t input = 0;
    // Track::input_right() and Track::capture_width() (ADR-0391).
    uint32_t input_right = UINT32_MAX;
    uint16_t capture_width = 1;
    uint8_t automation = 1;   // Track::Automation, Read
    // Track::touched() of the track that arrives here, as the publish found
    // it: the atomics still hold the departing track's (ADR-0027 §8).
    uint8_t touched = 0;
    // Track::vca_gain() of the track that arrives here (ADR-0048).
    float vca = 1.0f;
    // The strip filters of the same track (ADR-0371), packed as
    // Track::filters(): read in place of the atomic while it still holds
    // another track's (mix_view()).
    uint64_t filters = 0;
    // The track plays its freeze, which was printed through the strip's trim,
    // phase and filters: they must not act on it again (ADR-0387 §5). Set in
    // every plan, as `track` is, so it changes with the audio it is about.
    bool frozen = false;
    // The document track this plan plays on the engine track, 0 for none.
    // Set in every plan, with or without a mix_serial: the audio thread
    // moves what it keeps per track (a Latch) by it, and a mix serial
    // cannot say where a track came from when a block skipped the plan in
    // between, or when a plan puts the tracks back where the atomics are.
    uint64_t track = 0;
};

// One send slot of an engine track, as the same plan places the tracks:
// the send state Session::set_send() will hold for that strip and slot.
// A send's state is keyed by row (ADR-0022 sends, section 5), so it moves
// with its track at the swap as the fader does.
struct PlanSendMix {
    float level = 0.0f;   // linear
    float pan = 0.0f;
    bool follow_pan = true;
    bool mute = false;
    bool pre = false;
};

// The channels a track's fader plays: its chain's output.
inline uint16_t plan_track_out(const PlanTrack& t) {
    return t.out_channels > t.channels ? t.out_channels : t.channels;
}
// The planes an InsertChain node leaves.
inline uint16_t node_out_channels(const PlanNode& n) {
    return n.out_channels != 0 ? n.out_channels : n.channels;
}

struct PlanSizes {
    uint32_t tracks = 0;
    uint32_t segments = 0;
    uint32_t nodes = 0;
    uint32_t edges = 0;
    uint32_t chunk_slots = 0;
    uint32_t click_segments = 0;
    uint32_t track_mix = 0;   // engine tracks, or 0 for a plan that carries no mix
    uint32_t send_mix = 0;    // engine tracks x kStripSendSlots, or 0
    uint32_t auto_points = 0;
    uint32_t plugin_lanes = 0;
    uint32_t strips = 0;       // bus capacity + 1 for the Master, or 0
    uint32_t send_lanes = 0;
};

struct PlaybackPlan {
    // How the audio thread detects a new plan. Never the pointer: a freed
    // plan's address can come back for the next one (ADR-0009 §4.1).
    uint64_t epoch = 0;
    uint64_t model_revision = 0;
    PlanTrack* tracks = nullptr;
    uint32_t track_count = 0;
    PlanSegment* segments = nullptr;
    uint32_t segment_count = 0;
    PlanNode* nodes = nullptr;
    uint32_t node_count = 0;
    PlanEdge* edges = nullptr;
    uint32_t edge_count = 0;
    std::atomic<uint32_t>* chunk_slots = nullptr;
    uint32_t chunk_slot_count = 0;
    uint32_t chunk_frames = 0;           // the chunk size the slots assume
    // The engine tracks the document plays (ADR-0271). A plain TrackOut past
    // it is idle capacity: silence, unmetered, at no per-frame cost. Every
    // track unless a builder says otherwise.
    uint32_t live_tracks = UINT32_MAX;
    uint64_t peak_chunk_demand = 0;      // max over window positions
    uint32_t monitor_out[2] = {0, 1};    // indices into AudioBlock::outputs
    // The tempo map's beats, sorted by frame, and the outputs the click is
    // added to, after the bus gain (ADR-0020 §2).
    ClickSegment* click = nullptr;
    uint32_t click_count = 0;
    uint32_t click_out[2] = {0, 1};
    // PDC as built (ADR-0012 §7.3): the slowest path's latency at
    // HardwareOut; how far short of the alignment it needs the worst edge
    // was left by the maximum or the delay-line pool (non-zero is red); and
    // how many edges the pool left undelayed.
    uint32_t compensation_frames = 0;
    uint32_t compensation_shortfall_frames = 0;
    uint32_t undelayed_edges = 0;
    // The per-device pads around that compensation (ADR-0289 §3), which
    // the session's DevicePad applies to its inputs and outputs.
    DeviceAlignment devices;
    // The last InsertChain node, after which the hosts are woken once
    // (ADR-0012 §7.2 step 3); kNoNode when there is none.
    uint32_t last_insert_node = kNoNode;
    // Mono tracks pan as ((1 -+ pan) / 2) ^ pan_exponent, which is
    // pan_law_db at centre; precomputed so the audio thread takes no log.
    float pan_exponent = 0.5f;
    // ADR-0023 §4. Engine track e plays the plan's track at e, and its mix
    // is in Track's atomics, which the control thread writes. After a change
    // of track order those still hold the order the last plan played until
    // the control thread rewrites them, just after it publishes this plan.
    // Until a track's Track::mix_serial() is this plan's mix_serial, the
    // audio thread takes its mix from track_mix[e] instead, so the faders
    // move with the tracks at the swap and never before or after it. 0, and
    // no track_mix: the atomics are current.
    uint32_t mix_serial = 0;
    PlanTrackMix* track_mix = nullptr;
    uint32_t track_mix_count = 0;
    // The tracks' send slots the same way, at e * kStripSendSlots + slot:
    // read for a track strip's send while that track lags the plan.
    PlanSendMix* send_mix = nullptr;
    uint32_t send_mix_count = 0;
    // Every track's automation lanes, each sorted by `at` (ADR-0027 §2).
    PlanAutoPoint* auto_points = nullptr;
    uint32_t auto_point_count = 0;
    // Every chain's plugin parameter lanes, grouped by node (ADR-0027 §5);
    // their points are in auto_points with the mix lanes'.
    PlanPluginLane* plugin_lanes = nullptr;
    uint32_t plugin_lane_count = 0;
    // The aux returns' and the Master's lanes, and the sends' (ADR-0027
    // §10, plan_strip_lanes.h); their points are in auto_points too.
    PlanStrip* strips = nullptr;
    uint32_t strip_count = 0;
    PlanSendLane* send_lanes = nullptr;
    uint32_t send_lane_count = 0;
    // The nodes by level (ADR-0063 §1): level l is nodes [level_first[l],
    // level_first[l + 1]), the levels in order and contiguous, so walking
    // them in turn is the serial walk. create_plan() sizes the array at
    // node_count + 1 entries, as no graph has more levels than nodes.
    // level_count 0: the builder ran no level pass, and the plan is one
    // serial walk (plan_level_count() says 1 for a plan with nodes).
    uint32_t* level_first = nullptr;
    uint32_t level_count = 0;
};

// The levels a scheduler walks: the plan's, or one level holding every node
// for a plan whose builder set none.
inline uint32_t plan_level_count(const PlaybackPlan& plan) noexcept SONORA_RT {
    if (plan.level_count > 0) return plan.level_count;
    return plan.node_count > 0 ? 1u : 0u;
}

// Level l's node range, l < plan_level_count(plan).
inline void plan_level_range(const PlaybackPlan& plan, uint32_t l, uint32_t& first,
                             uint32_t& count) noexcept SONORA_RT {
    if (plan.level_count == 0) {
        first = 0;
        count = plan.node_count;
        return;
    }
    first = plan.level_first[l];
    count = plan.level_first[l + 1] - first;
}

// Automation is evaluated at timeline frames that are multiples of this and
// interpolated between them (ADR-0027 §2): anchored to the timeline, so a
// frame's value never depends on where a callback starts.
constexpr int64_t kAutoGridFrames = 32;

// A lane's value at frame t: linear between points, held before the first
// and after the last; at a step (two points at one frame) the second from
// that frame on. `n` > 0.
inline float auto_lane_value(const PlanAutoPoint* p, uint32_t n, int64_t t) noexcept SONORA_RT {
    if (t < p[0].at) return p[0].value;
    if (t >= p[n - 1].at) return p[n - 1].value;
    // p[lo].at <= t < p[hi].at, so lo ends on the last point at or before
    // t: a step's second.
    uint32_t lo = 0;
    uint32_t hi = n - 1;
    while (hi - lo > 1) {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (p[mid].at <= t) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const PlanAutoPoint& a = p[lo];
    const PlanAutoPoint& b = p[hi];
    // In double: two finite floats far apart, as a plugin parameter's range
    // allows, have a difference that overflows a float, and every frame
    // between them would be infinity. The result lies between them, so it
    // is finite as a float.
    const double x = static_cast<double>(t - a.at) / static_cast<double>(b.at - a.at);
    const double va = a.value;
    return static_cast<float>(va + x * (static_cast<double>(b.value) - va));
}

// model::kMinGainDb and kMaxGainDb, which engine/core cannot include;
// plan_builder.cpp asserts they agree.
constexpr float kAutoMinGainDb = -144.0f;
constexpr float kAutoMaxGainDb = 24.0f;

// 10 ^ (dB / 20), dB clamped to the model's range and NaN taken as the
// quiet end. A volume lane and engine/control's gain_of_db() for a fader
// both use it, so the two at one dB cannot drift apart.
inline float auto_gain_of_db(float db) noexcept SONORA_RT {
    if (!(db >= kAutoMinGainDb)) db = kAutoMinGainDb;
    if (db > kAutoMaxGainDb) db = kAutoMaxGainDb;
    return std::pow(10.0f, db / 20.0f);
}

// Its inverse, clamped the same way: silence is the lane's floor.
inline float auto_db_of_gain(float g) noexcept SONORA_RT {
    if (!(g > 0.0f)) return kAutoMinGainDb;
    const float db = 20.0f * std::log10(g);
    return db < kAutoMinGainDb ? kAutoMinGainDb : (db > kAutoMaxGainDb ? kAutoMaxGainDb : db);
}


static_assert(std::atomic<uint32_t>::is_always_lock_free, "chunk slots");

// One allocation of exactly these sizes, every byte written, every chunk
// slot kNoChunk, counts set and everything else zero. Never on the audio
// thread. Returns nullptr only if the allocation fails.
PlaybackPlan* create_plan(const PlanSizes& sizes);
void destroy_plan(PlaybackPlan* plan);

// Phase 2's fixed graph over the plan's tracks: TrackOut i for track i, then
// one BusSum, then one HardwareOut; edges grouped by to_node, delays 0,
// delay line = edge index. Needs nodes == tracks + 2 and edges == tracks + 1.
// Stable ids: track i's TrackOut is i + 1, so a swap that keeps the tracks
// keeps the ids.
void layout_monitor_graph(PlaybackPlan& plan);

constexpr uint32_t kBusSumStableId = 0xFFFF0001u;
constexpr uint32_t kHardwareOutStableId = 0xFFFF0002u;

// The slot that holds source chunk `chunk` of segment channel `ch`, or
// kNoChunk if the segment does not reach that chunk.
inline uint32_t chunk_slot_of(const PlanSegment& s, uint32_t ch,
                              uint64_t chunk) noexcept SONORA_RT {
    if (chunk < s.first_chunk_index[ch]) return kNoChunk;
    const uint64_t k = chunk - s.first_chunk_index[ch];
    if (k >= s.chunk_count[ch]) return kNoChunk;
    return s.first_chunk_slot[ch] + static_cast<uint32_t>(k);
}

}  // namespace sonora

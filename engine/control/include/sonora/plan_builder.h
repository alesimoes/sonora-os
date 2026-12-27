// SPDX-License-Identifier: GPL-3.0-or-later
//
// Builds the immutable PlaybackPlan the audio thread plays from a model
// snapshot (ADR-0007 §2: engine/control builds, engine/core defines the
// layout; ADR-0009 §4; timeline-model.md, "The playback plan").
//
// Never on the audio thread: it allocates and reads the model.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/plan_graph.h"
#include "sonora/playback_plan.h"

namespace sonora {

// The session's fixed maxima (PlaybackConfig) and cache geometry. A plan
// that exceeds one is refused, naming it.
struct BuildLimits {
    uint32_t engine_tracks = 0;
    uint32_t channels_per_track = 1;
    uint32_t max_segments = 0;
    uint32_t max_chunk_slots = 0;
    uint32_t chunk_frames = 16384;
    int64_t window_frames = 0;
    uint32_t pool_chunks = 0;
    // The session's delay-line pool and per-line maximum (ADR-0012 §7.3).
    // Past either the plan is still built, and the shortfall reported.
    uint32_t max_delay_frames = 0;
    uint32_t delay_lines = 0;
    // The open devices' latencies (ADR-0289 �3), Interface 1 first, and the
    // session's PlaybackConfig::max_device_pad_frames. None: one device.
    const DeviceLatency* devices = nullptr;
    uint32_t device_count = 0;
    uint32_t max_device_pad_frames = 0;
    // The session's aux buses (PlaybackConfig::max_buses, ADR-0022 §8).
    uint32_t max_buses = 0;
    // PlaybackConfig::max_plugin_lanes: the session refuses a plan with more.
    uint32_t max_plugin_lanes = 0;
    // PlaybackConfig::declick_frames: hard clip edges are smoothed over this
    // many frames (ADR-0386); 0 plays every edge as the document has it.
    uint32_t declick_frames = 0;
};

// What the control thread knows of a track's chain when it builds: the host
// channel slot and its generation, the parameter store's index and the
// checked latency. The builder has set `active` (the track has an active
// insert) and `chain_id` (the track id) before the call. A latency counts
// only with a slot and a node state: without either the chain is laid out
// unbound and passes its input through with latency 0 (layout_track_graph).
// Until checklist 5's resolver nothing binds a slot; tests bind one here.
// An aux return's chain and the Master's (ADR-0244) are asked for too, as
// the TrackEdit model::bus_chain_track() and master_chain_track() make,
// with `engine_track` engine_tracks + bus for a return and engine_tracks +
// the bus count for the Master: past every real engine track.
using ChainResolver = std::function<void(const model::TrackEdit& track, uint32_t engine_track,
                                         ChainBinding& binding)>;

// The host a strip with no chain bound is to play out into its dry signal
// (ADR-0012, amendment of 2026-11-29, "the last insert"): asked for every
// track, return and the Master (model::kMasterChain) the ChainResolver
// bound to no channel or was not asked about. True with the binding's
// prev_channel_slot, prev_channel_generation and node_state set: the strip
// then gets an InsertChain node with no channel and latency 0, its tail.
using TailResolver = std::function<bool(model::Id strip, ChainBinding& binding)>;

// Where a plugin lane lands in the chain the resolver bound (ADR-0027 §5):
// the instance's position in that chain and the dense index its host's scan
// gave the key, with the parameter's range, to which the builder clamps the
// lane's points as a knob's value is clamped. A lane on a `stepped`
// parameter (contracts/plugin ParamDesc) holds each point's value up to the
// next point instead of ramping through the values between.
struct LaneTarget {
    uint32_t instance = 0;
    uint32_t param = 0;
    float min = 0.0f;
    float max = 1.0f;
    bool stepped = false;
};
// Resolves ADR-0012's stable key of a lane on `insert`, an insert of
// `track`, against the instance table of the chain bound for it in the same
// build. False when that chain has no such insert or its plugin no such
// parameter: the lane is left out of the plan, never mapped to some other
// index.
using LaneResolver = std::function<bool(const model::TrackEdit& track, model::Id insert,
                                        const std::string& key, LaneTarget& target)>;

// What one build hands the next, so a swap keeps each track's channel state:
// the delay line of each pair of stable ids, and the stable key of each
// model track. A track keeps its key for the session whatever its position,
// so a delete or a reorder never hands it another track's delay history.
// Copyable: the publisher builds on a copy of the playing plan's, so a plan
// that is cancelled before it plays leaves no trace.
struct PlanContinuity {
    explicit PlanContinuity(uint32_t delay_lines = 0) : pool(delay_lines) {}
    DelayLinePool pool;
    std::unordered_map<model::Id, uint32_t> track_keys;
    uint32_t next_key = 1;
    // The same for aux buses (ADR-0022 §5), from a counter of their own:
    // their nodes' ids carry tags no track node has.
    std::unordered_map<model::Id, uint32_t> bus_keys;
    uint32_t next_bus_key = 1;
};

// What registering a model source gave (ADR-0301). Missing: its file is not
// there or does not open, `error` the reader's reason; its clips play
// silence and the build goes on. Refused: a limit (the source table is
// full), which refuses the plan as before.
enum class SlotOutcome { Ready, Missing, Refused };

// The engine source-table slot of a model source, registering it on first
// sight; `error` says why for anything but Ready.
using SourceSlot = std::function<SlotOutcome(const model::Source& source, uint32_t& slot,
                                             std::string& error)>;

// A source a plan plays silence for (ADR-0301).
struct MissingRef {
    model::Id source = 0;
    std::string path;     // as the document stores it
    std::string reason;   // the reader's words
    uint32_t clips = 0;   // regions of active playlists left out for it
    std::vector<model::Id> tracks;   // the tracks holding them, display order, each once
};

struct PlanReport {
    // Max over window positions of the chunks the plan needs resident
    // (ADR-0009 §4.3), and whether that is over half the pool: such a plan
    // may never become resident beside another, and is flagged before it
    // plays.
    uint64_t peak_chunk_demand = 0;
    bool over_half_pool = false;
    uint32_t segments = 0;
    uint32_t chunk_slots = 0;
    // PDC as built (ADR-0012 §7.3). A non-zero shortfall is shown in red:
    // the maximum or the delay-line pool left some path early by that much.
    uint32_t compensation_frames = 0;
    uint32_t compensation_shortfall_frames = 0;
    uint32_t clamped_edges = 0;
    uint32_t undelayed_edges = 0;
    // The per-device pads and the one target they make; its record_latency
    // is the session's input latency (Session::set_input_latency).
    DeviceAlignment devices;
    // Per engine track: its chain's latency, and how early it reaches the
    // bus.
    std::vector<uint32_t> track_latency;
    std::vector<uint32_t> track_shortfall;
    // ADR-0367: per engine track, 1 when a widening insert makes its mono
    // chain stereo in this plan (kTrackStereoOut).
    std::vector<uint8_t> track_stereo_out;
    // The same for each engine bus's chain and the Master's (ADR-0244).
    std::vector<uint32_t> bus_latency;
    uint32_t master_latency = 0;
    // MIDI and instrument tracks, which this version plays nothing on
    // (ADR-0014 M-1): the engine says so rather than look broken.
    uint32_t silent_midi_tracks = 0;
    // Chains keyed by an aux bus the document no longer has (ADR-0058): they
    // hear a silent key, and stay keyed.
    uint32_t missing_keys = 0;
    // Sources whose clips the plan leaves out, by id ascending (ADR-0301):
    // a gap in a lane is silence, so the audio thread meets nothing new.
    std::vector<MissingRef> missing;
};

// On success `out` is a plan with `epoch`, fully written, ready to hand to
// the disk reader as pending. On failure `out` is null and `error` says
// which limit or which object.
//
// Track i in display order plays on engine track i. Muted regions are left
// out. A crossfade extends its left region into its handle to cut + after
// and its right region back to cut - before, each faded over that span with
// the crossfade's shape, which replaces the region's own fade on that edge.
//
// A track with an active insert is TrackSource -> InsertChain -> TrackFader
// (ADR-0012 §7.1), bound through `chains` (may be empty); every edge into
// the bus is delayed so all tracks arrive aligned on the slowest, with lines
// and track keys from `continuity`, which the build updates.
//
// Aux bus i in display order is engine bus i, laid out after the tracks in
// an order where every bus comes after the buses that send to it, ties in
// display order; a track with a send is split at its pre-fader point
// (ADR-0022 §5). More buses than limits.max_buses, or sends that loop, are
// refused. A bound chain with a keyed insert hears its key bus's AuxSum
// (key_edges.h, ADR-0058); a key that closes a loop is refused too.
//
// A plugin lane is carried only on a chain bound to a host with a parameter
// store, and only when `lanes` resolves its key; more than
// limits.max_plugin_lanes carried is refused. Without `lanes` no plugin lane
// is played.
bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, const ChainResolver& chains,
                const LaneResolver& lanes, const TailResolver& tails, PlanContinuity& continuity,
                uint64_t epoch, PlaybackPlan*& out, PlanReport& report, std::string& error);
// No strip has a tail.
bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, const ChainResolver& chains,
                const LaneResolver& lanes, PlanContinuity& continuity, uint64_t epoch,
                PlaybackPlan*& out, PlanReport& report, std::string& error);
bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, const ChainResolver& chains,
                PlanContinuity& continuity, uint64_t epoch, PlaybackPlan*& out,
                PlanReport& report, std::string& error);
// No chain bound, a continuity of its own: for callers with no host and no
// plan before this one.
bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, uint64_t epoch, PlaybackPlan*& out,
                PlanReport& report, std::string& error);

// The plan's click segments (ADR-0020 §1): one per reachable entry of the
// session's tempo map, its beats the ticks on the grid of the bar in
// progress from the entry's tick to the next entry's, each at the frame
// model::MusicalMap::frame_at() gives it. Empty when the map does not
// build: the click is silent rather than wrong.
std::vector<ClickSegment> click_segments(const model::SessionSettings& settings);

// ((1 -+ pan) / 2) ^ exponent is `pan_law_db` at centre. The law is clamped
// to the model's range first, as gain_of_db() clamps.
float pan_exponent_for(float pan_law_db);

// 10 ^ (dB / 20), with dB clamped to [model::kMinGainDb, model::kMaxGainDb]
// and NaN taken as the quiet end. The model refuses anything outside, but a
// snapshot that never went through its validator must still put no inf, NaN
// or subnormal coefficient on the audio thread. It is core's
// auto_gain_of_db(), so a fader and a volume lane at one dB play the same.
float gain_of_db(float db);

// A region's clip gain line as the plan plays it: source frames and linear
// gains, appended to `out`; nothing for a flat clip. Also what consolidate
// renders, so the file sounds like the range it replaces.
void plan_gain_line(const model::Region& r, std::vector<PlanAutoPoint>& out);

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plan_builder.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "sonora/bus_order.h"
#include "sonora/click.h"
#include "sonora/graph_levels.h"
#include "sonora/key_edges.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/musical_map.h"
#include "sonora/plan_demand.h"
#include "plan_builder_regions.h"

namespace sonora {
namespace {

std::string str(uint64_t v) { return std::to_string(v); }


static_assert(static_cast<uint8_t>(model::FadeShape::Linear) ==
                  static_cast<uint8_t>(FadeCurve::Linear) &&
              static_cast<uint8_t>(model::FadeShape::EqualPower) ==
                  static_cast<uint8_t>(FadeCurve::EqualPower) &&
              static_cast<uint8_t>(model::FadeShape::SCurve) ==
                  static_cast<uint8_t>(FadeCurve::SCurve),
              "the builder casts one to the other");

float lane_value(float v, const LaneTarget& t) { return std::min(std::max(v, t.min), t.max); }

// A lane on a stepped parameter (ADR-0027 §5, #250 review) holds each
// point's value until the next point's frame, then steps: auto_lane_value
// reads two points at one frame as a step, so a hold is one more point, at
// the next point's frame with the value before it. Interpolated, a ramp
// from choice 0 to 3 would walk the plugin through 1 and 2. Points that
// already form a step, or keep the value, need none.
bool needs_hold(const model::AutomationPoint& a, const model::AutomationPoint& b, const LaneTarget& t) {
    return t.stepped && b.at > a.at && lane_value(a.value, t) != lane_value(b.value, t);
}

std::size_t plan_points(const model::AutomationLane& l, const LaneTarget& t) {
    std::size_t n = l.points.size();
    for (std::size_t i = 1; i < l.points.size(); ++i) n += needs_hold(l.points[i - 1], l.points[i], t) ? 1 : 0;
    return n;
}

}  // namespace

std::vector<ClickSegment> click_segments(const model::SessionSettings& settings) {
    std::vector<ClickSegment> out;
    model::MusicalMap map;
    std::string why;
    if (!map.build(settings, why)) return out;
    const auto& entries = map.entries();
    const std::size_t reachable = map.reachable();
    out.reserve(reachable);
    for (std::size_t k = 0; k < reachable; ++k) {
        const model::MusicalMap::Entry& e = entries[k];
        const model::Ticks bt = e.beat_ticks;
        if (bt <= 0 || e.beats == 0) continue;
        // A tempo change alone carries the bar in progress on (session-
        // format.md, "How the map is counted"), so its first beat is the
        // next on that bar's grid; a meter change starts a bar at its tick.
        const model::Ticks into = e.tick - e.bar_tick;
        const model::Ticks first = e.bar_tick + (into + bt - 1) / bt * bt;
        ClickSegment c;
        c.at = e.at;
        c.first_tick = static_cast<uint64_t>(first - e.tick);
        c.beat_ticks = static_cast<uint64_t>(bt);
        c.num = e.num;
        c.den = e.den;
        c.beats_per_bar = e.beats;
        c.first_beat = static_cast<uint32_t>(((first - e.bar_tick) / bt) % e.beats);
        if (k + 1 < reachable) {
            const model::Ticks end = entries[k + 1].tick;
            c.beats = first < end ? static_cast<uint64_t>((end - first + bt - 1) / bt) : 0;
        } else {
            c.beats = first <= model::kMaxMusical
                          ? static_cast<uint64_t>((model::kMaxMusical - first) / bt + 1)
                          : 0;
        }
        c.first_frame = c.beats != 0 ? click_beat_frame(c, 0) : e.at;
        out.push_back(c);
    }
    return out;
}

float pan_exponent_for(float pan_law_db) {
    if (!(pan_law_db >= model::kMinPanLawDb)) pan_law_db = model::kMinPanLawDb;
    if (pan_law_db > 0.0f) pan_law_db = 0.0f;
    // 0.5 ^ e = 10 ^ (law / 20)
    return static_cast<float>(pan_law_db / (20.0 * std::log10(0.5)));
}

static_assert(kAutoMinGainDb == model::kMinGainDb && kAutoMaxGainDb == model::kMaxGainDb,
              "a lane and a fader clamp to the same range");
static_assert(kAutoMinTrimDb == model::kMinTrimDb && kAutoMaxTrimDb == model::kMaxTrimDb,
              "the engine clamps a live trim to the range a trim lane holds");

float gain_of_db(float db) { return auto_gain_of_db(db); }

void plan_gain_line(const model::Region& r, std::vector<PlanAutoPoint>& out) {
    for (const model::GainPoint& p : r.gain_line) {
        out.push_back(PlanAutoPoint{p.at, gain_of_db(p.db)});
    }
}

namespace {

// An unbound strip whose last chain's host still plays (TailResolver) gets a
// chain node all the same, with no channel: the tail.
void bind_tail(const TailResolver& tails, model::Id strip, ChainBinding& b) {
    if (!tails || b.channel_slot != kNoChannelSlot) return;
    ChainBinding asked;
    if (!tails(strip, asked)) return;
    if (asked.prev_channel_slot == kNoChannelSlot || asked.node_state == kNoNodeState) return;
    b.active = true;
    b.chain_id = strip;
    b.node_state = asked.node_state;
    b.prev_channel_slot = asked.prev_channel_slot;
    b.prev_channel_generation = asked.prev_channel_generation;
}

}  // namespace

bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, uint64_t epoch, PlaybackPlan*& out,
                PlanReport& report, std::string& error) {
    PlanContinuity continuity(limits.delay_lines);
    return build_plan(snapshot, limits, source_slot, ChainResolver(), continuity, epoch, out,
                      report, error);
}

bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, const ChainResolver& chains,
                PlanContinuity& continuity, uint64_t epoch, PlaybackPlan*& out,
                PlanReport& report, std::string& error) {
    return build_plan(snapshot, limits, source_slot, chains, LaneResolver(), continuity, epoch,
                      out, report, error);
}

bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, const ChainResolver& chains,
                const LaneResolver& lanes, PlanContinuity& continuity, uint64_t epoch,
                PlaybackPlan*& out, PlanReport& report, std::string& error) {
    return build_plan(snapshot, limits, source_slot, chains, lanes, TailResolver(), continuity,
                      epoch, out, report, error);
}

bool build_plan(const model::Snapshot& snapshot, const BuildLimits& limits,
                const SourceSlot& source_slot, const ChainResolver& chains,
                const LaneResolver& lanes, const TailResolver& tails, PlanContinuity& continuity,
                uint64_t epoch, PlaybackPlan*& out, PlanReport& report, std::string& error) {
    out = nullptr;
    report = PlanReport{};
    const auto& tracks = snapshot.edit->tracks;
    // The audio thread divides by it.
    if (limits.chunk_frames == 0) {
        error = "the playback chunk size is 0";
        return false;
    }
    if (tracks.size() > limits.engine_tracks) {
        error = "the session has " + str(tracks.size()) + " tracks; the engine was created with " +
                str(limits.engine_tracks) + " (limit: tracks)";
        return false;
    }
    const auto& buses = snapshot.edit->buses;
    if (buses.size() > limits.max_buses) {
        error = "the session has " + str(buses.size()) + " aux buses; the engine was created with " +
                str(limits.max_buses) + " (limit: max_buses)";
        return false;
    }

    // Per engine track, flattened, in timeline order.
    std::vector<std::vector<PlanSegment>> per_track(limits.engine_tracks);
    std::vector<uint16_t> track_channels(limits.engine_tracks,
                                         static_cast<uint16_t>(limits.channels_per_track));
    plan_regions::SourceLookup sources(source_slot);
    // Every region's clip gain line, back to back; a segment names its run by
    // offset, rebased onto the plan's auto_points when they are laid out.
    std::vector<PlanAutoPoint> gain_points;
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        const model::TrackEdit& t = *tracks[ti];
        const std::string where = "track \"" + t.name + "\"";
        if (t.kind != model::TrackKind::Audio) {
            // Its engine track plays silence, through the instrument
            // track's inserts if it has any, until MIDI reaches the audio
            // thread (ADR-0014 M-3) and instruments are hosted (M-5).
            if (t.kind == model::TrackKind::Instrument) track_channels[ti] = t.channels;
            ++report.silent_midi_tracks;
            continue;
        }
        if (t.channels < 1 || t.channels > 2) {
            error = where + " has " + str(t.channels) +
                    " channels; Phase 2 plays mono and stereo tracks";
            return false;
        }
        track_channels[ti] = t.channels;
        if (!plan_regions::flatten_track(snapshot, t, where, sources, gain_points, per_track[ti],
                                         error)) {
            return false;
        }
    }
    for (auto& [id, m] : sources.missing) report.missing.push_back(std::move(m));

    // Chunk slots: per segment and channel, one per source chunk it spans.
    const uint32_t chunk = limits.chunk_frames;
    uint64_t segment_total = 0;
    uint64_t slot_total = 0;
    for (auto& segs : per_track) {
        for (PlanSegment& s : segs) {
            const int64_t last_frame = s.source_offset + (s.end - s.start) - 1;
            const auto first = static_cast<uint32_t>(s.source_offset / chunk);
            const auto count = static_cast<uint32_t>(last_frame / chunk - first + 1);
            for (uint16_t c = 0; c < s.channels; ++c) {
                s.first_chunk_slot[c] = static_cast<uint32_t>(slot_total);
                s.first_chunk_index[c] = first;
                s.chunk_count[c] = count;
                slot_total += count;
            }
        }
        segment_total += segs.size();
    }
    if (segment_total > limits.max_segments) {
        error = "the plan needs " + str(segment_total) + " segments; the session allows " +
                str(limits.max_segments) + " (limit: max_segments)";
        return false;
    }
    if (slot_total > limits.max_chunk_slots) {
        error = "the plan needs " + str(slot_total) + " chunk slots; the session allows " +
                str(limits.max_chunk_slots) + " (limit: max_chunk_slots)";
        return false;
    }

    // A track with no active insert keeps the fused TrackOut (ADR-0012 §7.1).
    std::vector<ChainBinding> bindings(limits.engine_tracks);
    for (uint32_t ti = 0; ti < limits.engine_tracks; ++ti) {
        bindings[ti].stable_key = kSpareTrackKeyTag | (ti + 1);
    }
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        const model::TrackEdit& t = *tracks[ti];
        ChainBinding& b = bindings[ti];
        auto key = continuity.track_keys.find(t.id);
        if (key == continuity.track_keys.end()) {
            if (continuity.next_key > kMaxTrackKey) {
                error = "the session has seen more than " + str(kMaxTrackKey) +
                        " tracks; save and reopen it (limit: track keys)";
                return false;
            }
            key = continuity.track_keys.emplace(t.id, continuity.next_key++).first;
        }
        b.stable_key = key->second;
        b.active = std::any_of(t.inserts.begin(), t.inserts.end(),
                               [](const model::Insert& in) { return in.active; });
        if (!b.active) {
            bind_tail(tails, t.id, b);
            continue;
        }
        b.chain_id = t.id;
        if (chains) chains(t, static_cast<uint32_t>(ti), b);
        // The resolver binds a chain; it decides neither whether there is
        // one nor the track's key.
        b.active = true;
        b.stable_key = key->second;
        bind_tail(tails, t.id, b);
    }

    // Sends and aux buses (ADR-0022 §5). Engine bus b is the document's bus
    // b in display order.
    const auto bus_count = static_cast<uint32_t>(buses.size());
    std::unordered_map<model::Id, uint32_t> bus_index;
    std::vector<uint32_t> bus_keys(bus_count);
    for (uint32_t b = 0; b < bus_count; ++b) {
        bus_index.emplace(buses[b].id, b);
        auto key = continuity.bus_keys.find(buses[b].id);
        if (key == continuity.bus_keys.end()) {
            if (continuity.next_bus_key > kMaxTrackKey) {
                error = "the session has seen more than " + str(kMaxTrackKey) +
                        " aux buses; save and reopen it (limit: bus keys)";
                return false;
            }
            key = continuity.bus_keys.emplace(buses[b].id, continuity.next_bus_key++).first;
        }
        bus_keys[b] = key->second;
    }
    std::vector<SendBinding> sends;
    const auto bind_sends = [&](const std::vector<model::Send>& from, uint32_t strip) {
        for (const model::Send& sd : from) {
            const auto it = bus_index.find(sd.bus);
            if (it == bus_index.end()) continue;   // check_invariants refuses it
            sends.push_back(SendBinding{strip, sd.slot, it->second});
        }
    };
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        bind_sends(tracks[ti]->sends, static_cast<uint32_t>(ti));
    }
    for (uint32_t b = 0; b < bus_count; ++b) bind_sends(buses[b].sends, limits.engine_tracks + b);
    // Outputs (ADR-0024 §6): an engine bus index, or kNoBus for the Master.
    std::vector<uint32_t> track_outputs(limits.engine_tracks, kNoBus);
    std::vector<uint32_t> bus_outputs(bus_count, kNoBus);
    for (std::size_t ti = 0; ti < tracks.size() && ti < limits.engine_tracks; ++ti) {
        const auto it = bus_index.find(tracks[ti]->output);
        if (tracks[ti]->output != model::kMasterOutput && it != bus_index.end()) {
            track_outputs[ti] = it->second;
        }
    }
    for (uint32_t b = 0; b < bus_count; ++b) {
        const auto it = bus_index.find(buses[b].output);
        if (buses[b].output != model::kMasterOutput && it != bus_index.end()) {
            bus_outputs[b] = it->second;
        }
    }
    std::vector<uint32_t> bus_order;
    if (!order_buses(limits.engine_tracks, sends, bus_outputs, bus_order)) {
        error = "the aux buses' sends and outputs make a feedback loop; the plan is not built";
        return false;
    }
    MixLayout mix;
    mix.bus_count = bus_count;
    mix.bus_keys = bus_keys.data();
    mix.bus_order = bus_order.data();
    mix.sends = sends.data();
    mix.send_count = static_cast<uint32_t>(sends.size());
    mix.track_outputs = track_outputs.data();
    mix.bus_outputs = bus_outputs.data();
    // Output paths (ADR-0060): the pair a bus plays on, past the device's
    // outputs or not (the session writes a missing output nowhere).
    std::vector<uint16_t> bus_hardware(bus_count, kNoHardware);
    std::vector<uint8_t> bus_hardware_width(bus_count, 2);
    for (uint32_t b = 0; b < bus_count; ++b) {
        if (buses[b].hardware != model::kNoHardwareOut) bus_hardware[b] = buses[b].hardware;
        bus_hardware_width[b] = buses[b].hardware_width;
    }
    mix.bus_hardware = bus_hardware.data();
    mix.bus_hardware_width = bus_hardware_width.data();
    // A path on Main's outputs goes through Main (Pro Tools' sub-path of the
    // Master's output path), as plan->monitor_out below plays them.
    mix.main_out[0] = snapshot.mix.bus.outputs[0];
    mix.main_out[1] = snapshot.mix.bus.outputs[1];
    // ADR-0244: a return's chain and the Master's, bound as a track's.
    const auto has_active = [](const std::vector<model::Insert>& list) {
        return std::any_of(list.begin(), list.end(),
                           [](const model::Insert& in) { return in.active; });
    };
    std::vector<ChainBinding> bus_chains(bus_count);
    for (uint32_t b = 0; b < bus_count; ++b) {
        ChainBinding& c = bus_chains[b];
        c.stable_key = bus_keys[b];
        if (!has_active(buses[b].inserts)) {
            bind_tail(tails, buses[b].id, c);
            continue;
        }
        c.active = true;
        c.chain_id = buses[b].id;
        if (chains) chains(*model::bus_chain_track(buses[b]), limits.engine_tracks + b, c);
        c.active = true;
        c.stable_key = bus_keys[b];
        bind_tail(tails, buses[b].id, c);
    }
    ChainBinding master_chain;
    if (has_active(snapshot.edit->master_inserts)) {
        master_chain.active = true;
        master_chain.chain_id = model::kMasterChain;
        if (chains) {
            chains(*model::master_chain_track(*snapshot.edit), limits.engine_tracks + bus_count,
                   master_chain);
        }
        master_chain.active = true;
    }
    bind_tail(tails, model::kMasterChain, master_chain);
    mix.bus_chains = bus_chains.data();
    mix.master_chain = &master_chain;
    const GraphSize graph = mix_graph_size(limits.engine_tracks, bindings.data(), mix);
    const std::vector<uint32_t> keys = chain_keys(tracks, bindings, bus_index);

    PlanSizes sizes;
    sizes.tracks = limits.engine_tracks;
    sizes.segments = static_cast<uint32_t>(segment_total);
    sizes.nodes = graph.nodes;
    sizes.edges = graph.edges + key_edge_count(keys);
    sizes.chunk_slots = static_cast<uint32_t>(slot_total);
    const std::vector<ClickSegment> click = click_segments(snapshot.settings);
    sizes.click_segments = static_cast<uint32_t>(click.size());
    // Filled, and given a mix_serial, by PlaybackController when the plan
    // moves tracks between engine tracks (ADR-0023 §4).
    sizes.track_mix = limits.engine_tracks;
    sizes.send_mix = limits.engine_tracks * kStripSendSlots;
    // Each track's volume, pan and trim lanes (ADR-0027 §2, §8), copied
    // whole: the plan stays one allocation the audio thread only reads.
    const auto lane_of = [](const model::TrackEdit& t, uint32_t k) {
        return t.lane(k == kAutoVolume ? model::AutomationParam::Volume
                      : k == kAutoPan  ? model::AutomationParam::Pan
                                       : model::AutomationParam::VolumeTrim);
    };
    std::size_t auto_total = 0;
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        for (uint32_t k = 0; k < kAutoParams; ++k) {
            if (const model::AutomationLane* l = lane_of(*tracks[ti], k)) {
                auto_total += l->points.size();
            }
        }
    }
    // Plugin lanes (ADR-0027 §5), grouped by track in display order as the
    // chain nodes are laid out. Only a chain whose node will name a store
    // takes changes; an unbound or silent one would never play its lanes.
    struct PluginLane {
        LaneTarget target;
        const model::AutomationLane* lane;
    };
    std::vector<PluginLane> plugin_lanes;
    std::vector<uint32_t> lanes_first(limits.engine_tracks, 0);
    std::vector<uint32_t> lanes_count(limits.engine_tracks, 0);
    for (std::size_t ti = 0; lanes && ti < tracks.size(); ++ti) {
        const ChainBinding& b = bindings[ti];
        const bool bound = b.active && b.channel_slot != kNoChannelSlot &&
                           b.channel_slot != kSilentChannelSlot && b.node_state != kNoNodeState &&
                           b.param_store != kNoParamStore;
        if (!bound) continue;
        lanes_first[ti] = static_cast<uint32_t>(plugin_lanes.size());
        for (const auto& lp : tracks[ti]->automation) {
            if (lp->param != model::AutomationParam::Plugin || lp->points.empty()) continue;
            // The model refuses non-finite values, so one here is a broken
            // document. A NaN passes the clamp below unchanged and would
            // reach the host as a parameter value: the lane is left out, as
            // a key that resolves to nothing is, and the rest still plays.
            const bool finite = std::all_of(lp->points.begin(), lp->points.end(),
                                            [](const model::AutomationPoint& p) {
                                                return std::isfinite(p.value);
                                            });
            if (!finite) continue;
            LaneTarget target;
            if (!lanes(*tracks[ti], lp->insert, lp->key, target)) continue;
            plugin_lanes.push_back(PluginLane{target, lp.get()});
            auto_total += plan_points(*lp, target);
        }
        lanes_count[ti] = static_cast<uint32_t>(plugin_lanes.size()) - lanes_first[ti];
    }
    if (plugin_lanes.size() > limits.max_plugin_lanes) {
        error = "the plan needs " + str(plugin_lanes.size()) + " plugin lanes; the session allows " +
                str(limits.max_plugin_lanes) + " (limit: max_plugin_lanes)";
        return false;
    }
    sizes.plugin_lanes = static_cast<uint32_t>(plugin_lanes.size());
    const std::size_t gain_base = auto_total;
    sizes.auto_points = static_cast<uint32_t>(auto_total + gain_points.size());
    PlaybackPlan* plan = create_plan(sizes);
    if (!plan) {
        error = "out of memory for a plan of " + str(segment_total) + " segments";
        return false;
    }
    plan->epoch = epoch;
    plan->model_revision = snapshot.revision;
    plan->live_tracks = static_cast<uint32_t>(tracks.size());
    plan->chunk_frames = chunk;
    const model::MonitorBus& bus = snapshot.mix.bus;
    plan->monitor_out[0] = bus.outputs[0];
    plan->monitor_out[1] = bus.outputs[1];
    plan->pan_exponent = pan_exponent_for(bus.pan_law_db);
    // Phase 2's click goes where the monitor bus goes (ADR-0020 §2).
    plan->click_out[0] = bus.outputs[0];
    plan->click_out[1] = bus.outputs[1];
    std::copy(click.begin(), click.end(), plan->click);
    uint32_t at = 0;
    for (uint32_t t = 0; t < limits.engine_tracks; ++t) {
        PlanTrack& pt = plan->tracks[t];
        pt.engine_track = t;
        pt.channels = track_channels[t];
        pt.first_segment = at;
        pt.segment_count = static_cast<uint32_t>(per_track[t].size());
        for (const PlanSegment& s : per_track[t]) {
            plan->segments[at] = s;
            plan->segments[at].gain_first += static_cast<uint32_t>(gain_base);
            ++at;
        }
    }
    uint32_t auto_at = 0;
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        PlanTrack& pt = plan->tracks[ti];
        for (uint32_t k = 0; k < kAutoParams; ++k) {
            const model::AutomationLane* l = lane_of(*tracks[ti], k);
            if (l == nullptr) continue;
            pt.auto_first[k] = auto_at;
            pt.auto_count[k] = static_cast<uint32_t>(l->points.size());
            for (const model::AutomationPoint& p : l->points) {
                plan->auto_points[auto_at++] = PlanAutoPoint{p.at, p.value};
            }
        }
    }
    for (std::size_t li = 0; li < plugin_lanes.size(); ++li) {
        const PluginLane& pl = plugin_lanes[li];
        PlanPluginLane& lane = plan->plugin_lanes[li];
        lane.instance = pl.target.instance;
        lane.param = pl.target.param;
        lane.first = auto_at;
        lane.count = static_cast<uint32_t>(plan_points(*pl.lane, pl.target));
        const auto& points = pl.lane->points;
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (i > 0 && needs_hold(points[i - 1], points[i], pl.target)) {
                plan->auto_points[auto_at++] = PlanAutoPoint{points[i].at, lane_value(points[i - 1].value, pl.target)};
            }
            plan->auto_points[auto_at++] = PlanAutoPoint{points[i].at, lane_value(points[i].value, pl.target)};
        }
    }
    std::copy(gain_points.begin(), gain_points.end(), plan->auto_points + gain_base);
    layout_mix_graph(*plan, bindings.data(), mix);
    for (uint32_t ni = 0; ni < plan->node_count; ++ni) {
        PlanNode& n = plan->nodes[ni];
        if (n.kind != NodeKind::InsertChain || n.strip != ChainStrip::Track ||
            n.param_store == kNoParamStore) {
            continue;
        }
        const uint32_t t = plan->tracks[n.track].engine_track;
        if (t >= limits.engine_tracks) continue;
        n.first_plugin_lane = lanes_first[t];
        n.plugin_lane_count = lanes_count[t];
    }
    KeyEdgeResult keyed;
    if (!add_key_edges(*plan, keys, keyed, error)) {
        destroy_plan(plan);
        return false;
    }
    report.missing_keys = keyed.missing;
    report.track_shortfall.assign(limits.engine_tracks, 0);
    const Compensation comp =
        compensate(*plan, limits.max_delay_frames, continuity.pool, report.track_shortfall.data());
    report.compensation_frames = comp.compensation_frames;
    report.compensation_shortfall_frames = comp.shortfall_frames;
    report.clamped_edges = comp.clamped_edges;
    report.undelayed_edges = comp.undelayed_edges;
    plan->devices = align_devices(limits.devices, limits.device_count, comp.compensation_frames,
                                  limits.max_device_pad_frames);
    report.devices = plan->devices;
    // ADR-0063 §1: after compensate(), which it leaves as it found it (delay
    // lines by stable id, edges in place). A plan it refuses keeps one serial
    // level, which is still a correct plan.
    assign_plan_levels(*plan);
    // What the plan carries, not what the resolver asked for: a binding the
    // layout left unbound plays with latency 0, and the state block must
    // show the latency that is compensated (PR #59 re-review).
    report.track_latency.assign(limits.engine_tracks, 0);
    report.bus_latency.assign(bus_count, 0);
    for (uint32_t ni = 0; ni < plan->node_count; ++ni) {
        const PlanNode& n = plan->nodes[ni];
        if (n.kind != NodeKind::InsertChain) continue;
        if (n.strip == ChainStrip::Bus) {
            if (n.track < bus_count) report.bus_latency[n.track] = n.latency_frames;
            continue;
        }
        if (n.strip == ChainStrip::Master) {
            report.master_latency = n.latency_frames;
            continue;
        }
        const uint32_t t = plan->tracks[n.track].engine_track;
        if (t < limits.engine_tracks) report.track_latency[t] = n.latency_frames;
    }

    const uint64_t peak = peak_chunk_demand(per_track, limits.window_frames, chunk);
    plan->peak_chunk_demand = peak;
    report.peak_chunk_demand = peak;
    report.over_half_pool = peak * 2 > limits.pool_chunks;
    report.segments = sizes.segments;
    report.chunk_slots = sizes.chunk_slots;
    out = plan;
    return true;
}

}  // namespace sonora

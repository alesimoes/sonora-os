// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plan_graph.h"

#include <algorithm>

namespace sonora {

namespace {

// Each bus's place in the plan's order; kNoNode for a bus not in it.
std::vector<uint32_t> bus_positions(const MixLayout& mix) {
    std::vector<uint32_t> pos(mix.bus_count, kNoNode);
    for (uint32_t i = 0; mix.bus_order != nullptr && i < mix.bus_count; ++i) {
        if (mix.bus_order[i] < mix.bus_count) pos[mix.bus_order[i]] = i;
    }
    return pos;
}

// A send the layout can lay out: slot, strip and bus in range, and a bus
// source placed before its destination, so the edge goes forward.
bool usable(const SendBinding& s, uint32_t tracks, const MixLayout& mix,
            const std::vector<uint32_t>& pos) {
    if (s.slot >= kStripSendSlots || s.bus >= mix.bus_count || pos[s.bus] == kNoNode) return false;
    if (s.strip < tracks) return true;
    const uint32_t from = s.strip - tracks;
    return from < mix.bus_count && pos[from] != kNoNode && pos[from] < pos[s.bus];
}

// The bus each strip feeds, or kNoBus for the BusSum: tracks first, then
// buses. An output that is out of range, not in the order, or not after its
// own source is the BusSum's, so the edge always goes forward.
std::vector<uint32_t> resolve_outputs(uint32_t tracks, const MixLayout& mix,
                                      const std::vector<uint32_t>& pos) {
    std::vector<uint32_t> dest(tracks + mix.bus_count, kNoBus);
    for (uint32_t t = 0; mix.track_outputs != nullptr && t < tracks; ++t) {
        const uint32_t o = mix.track_outputs[t];
        if (o < mix.bus_count && pos[o] != kNoNode) dest[t] = o;
    }
    for (uint32_t b = 0; mix.bus_outputs != nullptr && b < mix.bus_count; ++b) {
        const uint32_t o = mix.bus_outputs[b];
        if (pos[b] != kNoNode && o < mix.bus_count && pos[o] != kNoNode && pos[b] < pos[o]) {
            dest[tracks + b] = o;
        }
    }
    return dest;
}

constexpr uint8_t kMainNone = 0xFF;

// Where engine bus `b`, a path, sits in Main: 0 Main's whole pair, 1 its
// left, 2 its right, kMainNone outside it. A stereo path swapped against
// Main's pair or straddling it is not Main and stays direct.
uint8_t main_side(const MixLayout& mix, uint32_t b) {
    const uint32_t first = mix.bus_hardware[b];
    const uint8_t width = mix.bus_hardware_width != nullptr ? mix.bus_hardware_width[b] : 2;
    if (mix.main_out[0] == kNoMainOut) return kMainNone;
    if (width == 1) return first == mix.main_out[0] ? 1 : first == mix.main_out[1] ? 2 : kMainNone;
    return first == mix.main_out[0] && first + 1u == mix.main_out[1] ? 0 : kMainNone;
}

// Whether the bus in plan position `i` is an output path the layout places
// as a PathOut, past Main.
bool is_path(const MixLayout& mix, uint32_t i) {
    if (mix.bus_hardware == nullptr || mix.bus_order == nullptr) return false;
    const uint32_t b = mix.bus_order[i];
    return b < mix.bus_count && mix.bus_hardware[b] != kNoHardware &&
           main_side(mix, b) == kMainNone;
}

// The AuxFader's fold for bus `b`: a mono path inside Main, onto its side.
uint8_t fader_fold(const MixLayout& mix, uint32_t b) {
    if (mix.bus_hardware == nullptr || mix.bus_hardware[b] == kNoHardware) return 0;
    const uint8_t side = main_side(mix, b);
    return side == 1 || side == 2 ? side : 0;
}

// A path's return does not feed the BusSum: it is neither another bus's
// (an index) nor the BusSum's (kNoBus).
constexpr uint32_t kHardwareBus = 0xFFFFFFFEu;

bool bus_chain_active(const MixLayout& mix, uint32_t b) {
    return mix.bus_chains != nullptr && mix.bus_chains[b].active;
}

bool master_chain_active(const MixLayout& mix) {
    return mix.master_chain != nullptr && mix.master_chain->active;
}

// An InsertChain node with one input edge, `from`, bound as `c` says.
//
// The builder decides "unbound" (PR #59, rt-engineer ruling 1): a binding
// with no slot or no node state cannot run on a host, so the session passes
// it through, and a pass-through has no latency. Laid out with its latency,
// compensate() would delay every other path for a delay this one never
// has, and it would arrive early. A silent chain is laid out with its
// latency whatever its node state: it plays silence, delayed or not, and
// keeping the latency is what stops a fault from realigning the mix
// (amendment of 2026-10-14, change A). It names no store: no change reaches
// it.
void write_chain(PlaybackPlan& plan, uint32_t n, uint32_t& e, uint32_t from, uint32_t stable_id,
                 uint32_t track, ChainStrip strip, uint16_t channels, const ChainBinding& c) {
    PlanNode& ch = plan.nodes[n];
    ch = PlanNode{};
    ch.kind = NodeKind::InsertChain;
    ch.stable_id = stable_id;
    ch.first_input_edge = e;
    ch.input_edge_count = 1;
    ch.scratch_buffer = n;
    ch.track = track;
    ch.strip = strip;
    if (c.channel_slot == kSilentChannelSlot) {
        ch.channel_slot = kSilentChannelSlot;
        ch.node_state = c.node_state;
        ch.latency_frames = c.latency_frames;
        // Silent keeps its width, so the strip does not change shape under
        // a fault (ADR-0367).
        if (c.out_channels > channels) ch.out_channels = c.out_channels;
    }
    const bool bound = c.channel_slot != kNoChannelSlot && c.channel_slot != kSilentChannelSlot &&
                       c.node_state != kNoNodeState;
    if (bound) {
        ch.channel_slot = c.channel_slot;
        ch.channel_generation = c.channel_generation;
        ch.prev_channel_slot = c.prev_channel_slot;
        ch.prev_channel_generation = c.prev_channel_generation;
        ch.param_store = c.param_store;
        ch.node_state = c.node_state;
        ch.latency_frames = c.latency_frames;
        // Only a host that runs widens: unbound, the track passes through
        // at its own width.
        if (c.out_channels > channels) ch.out_channels = c.out_channels;
    } else if (c.channel_slot == kNoChannelSlot && c.prev_channel_slot != kNoChannelSlot &&
               c.node_state != kNoNodeState) {
        // The tail of a chain whose last insert left: unbound, latency 0,
        // with the channel to play out and the node it played through.
        ch.prev_channel_slot = c.prev_channel_slot;
        ch.prev_channel_generation = c.prev_channel_generation;
        ch.node_state = c.node_state;
        // A widening insert's tail is stereo: the strip keeps its shape
        // until the tail has played out (ADR-0367).
        if (c.out_channels > channels) ch.out_channels = c.out_channels;
    }
    ch.channels = channels;
    ch.chain_id = c.chain_id;
    plan.edges[e++] = PlanEdge{from, n, 0, kNoDelayLine};
    plan.last_insert_node = n;
}

}  // namespace

GraphSize mix_graph_size(uint32_t tracks, const ChainBinding* chains, const MixLayout& mix) {
    const std::vector<uint32_t> pos = bus_positions(mix);
    std::vector<uint8_t> has_send(tracks, 0);
    uint32_t sends = 0;
    for (uint32_t k = 0; k < mix.send_count; ++k) {
        const SendBinding& s = mix.sends[k];
        if (!usable(s, tracks, mix, pos)) continue;
        ++sends;
        if (s.strip < tracks) has_send[s.strip] = 1;
    }
    GraphSize g{2, 1};
    for (uint32_t t = 0; t < tracks; ++t) {
        const uint32_t per = chains && chains[t].active ? 3 : has_send[t] ? 2 : 1;
        g.nodes += per;
        g.edges += per;
    }
    g.nodes += 2 * mix.bus_count;
    g.edges += 2 * mix.bus_count + sends;
    for (uint32_t b = 0; b < mix.bus_count; ++b) {
        if (!bus_chain_active(mix, b)) continue;
        ++g.nodes;
        ++g.edges;
    }
    if (master_chain_active(mix)) {
        ++g.nodes;
        ++g.edges;
    }
    for (uint32_t i = 0; i < mix.bus_count; ++i) {
        if (!is_path(mix, i)) continue;
        ++g.nodes;
        ++g.edges;
    }
    return g;
}

void layout_mix_graph(PlaybackPlan& plan, const ChainBinding* chains, const MixLayout& mix) {
    const uint32_t tracks = plan.track_count;
    const uint32_t buses = mix.bus_count;
    const std::vector<uint32_t> pos = bus_positions(mix);
    std::vector<uint32_t> dest = resolve_outputs(tracks, mix, pos);
    for (uint32_t i = 0; i < buses; ++i) {
        if (is_path(mix, i)) dest[tracks + mix.bus_order[i]] = kHardwareBus;
    }
    std::vector<SendBinding> sends;
    std::vector<uint8_t> has_send(tracks, 0);
    for (uint32_t k = 0; k < mix.send_count; ++k) {
        const SendBinding& s = mix.sends[k];
        if (!usable(s, tracks, mix, pos)) continue;
        sends.push_back(s);
        if (s.strip < tracks) has_send[s.strip] = 1;
    }
    // The summing order (ADR-0022 ยง7): source strips in plan order, tracks
    // first, then slots. Stable, so nothing depends on the input's order.
    const auto source_order = [&](const SendBinding& s) {
        return s.strip < tracks ? s.strip : tracks + pos[s.strip - tracks];
    };
    std::stable_sort(sends.begin(), sends.end(), [&](const SendBinding& a, const SendBinding& b) {
        const uint32_t oa = source_order(a);
        const uint32_t ob = source_order(b);
        return oa != ob ? oa < ob : a.slot < b.slot;
    });

    uint32_t n = 0;
    uint32_t e = 0;
    // The node feeding the bus from each track, for the BusSum's edges, and
    // each strip's pre-fader node, which its sends leave from.
    std::vector<uint32_t> last(tracks);
    std::vector<uint32_t> pre(tracks + buses, kNoNode);
    plan.last_insert_node = kNoNode;
    for (uint32_t t = 0; t < tracks; ++t) {
        const uint32_t id = chains && chains[t].stable_key != 0 ? chains[t].stable_key : t + 1;
        const bool active = chains && chains[t].active;
        if (!active && !has_send[t]) {
            plan.nodes[n] = PlanNode{};
            plan.nodes[n].kind = NodeKind::TrackOut;
            plan.nodes[n].stable_id = id;
            plan.nodes[n].scratch_buffer = n;
            plan.nodes[n].track = t;
            last[t] = n++;
            continue;
        }
        const uint16_t channels = plan.tracks[t].channels;
        const uint32_t source = n;
        PlanNode& s = plan.nodes[n];
        s = PlanNode{};
        s.kind = NodeKind::TrackSource;
        s.stable_id = kTrackSourceIdTag | id;
        s.scratch_buffer = n;
        s.track = t;
        s.channels = channels;
        ++n;
        pre[t] = source;

        if (active) {
            write_chain(plan, n, e, source, kInsertChainIdTag | id, t, ChainStrip::Track, channels,
                        chains[t]);
            pre[t] = n++;
        }

        PlanNode& f = plan.nodes[n];
        f = PlanNode{};
        f.kind = NodeKind::TrackFader;
        // Split for its sends alone, it takes the TrackOut's id: its edge
        // into the bus keeps its pair, so a first send or the last one's
        // removal keeps the dry path's delay line (#163 review).
        f.stable_id = active ? kTrackFaderIdTag | id : id;
        f.first_input_edge = e;
        f.input_edge_count = 1;
        f.scratch_buffer = n;
        f.track = t;
        plan.edges[e++] = PlanEdge{pre[t], n, 0, kNoDelayLine};
        last[t] = n++;
    }

    std::vector<uint32_t> returns(buses);
    for (uint32_t i = 0; i < buses; ++i) {
        const uint32_t b = mix.bus_order[i];
        const uint32_t key = mix.bus_keys != nullptr ? mix.bus_keys[b] : b + 1;
        const uint32_t sum = n;
        PlanNode& a = plan.nodes[n];
        a = PlanNode{};
        a.kind = NodeKind::AuxSum;
        a.stable_id = kAuxSumIdTag | key;
        a.first_input_edge = e;
        a.scratch_buffer = n;
        a.track = b;
        // The strips routed here, tracks in order, then the buses in plan
        // order, then the sends (ADR-0024 ง6).
        for (uint32_t t = 0; t < tracks; ++t) {
            if (dest[t] != b) continue;
            plan.edges[e++] = PlanEdge{last[t], sum, 0, kNoDelayLine};
            ++plan.nodes[sum].input_edge_count;
        }
        for (uint32_t j = 0; j < i; ++j) {
            if (dest[tracks + mix.bus_order[j]] != b) continue;
            plan.edges[e++] = PlanEdge{returns[j], sum, 0, kNoDelayLine};
            ++plan.nodes[sum].input_edge_count;
        }
        for (const SendBinding& s : sends) {
            if (s.bus != b) continue;
            PlanEdge edge{pre[s.strip], sum, 0, kNoDelayLine};
            edge.send = s.strip * kStripSendSlots + s.slot;
            plan.edges[e++] = edge;
            ++plan.nodes[sum].input_edge_count;
        }
        ++n;
        pre[tracks + b] = sum;
        // ADR-0244: the return's chain, post-sum and pre-fader; its sends
        // leave after it, as a track's leave after its inserts.
        if (bus_chain_active(mix, b)) {
            write_chain(plan, n, e, sum, kAuxChainIdTag | key, b, ChainStrip::Bus, 2,
                        mix.bus_chains[b]);
            pre[tracks + b] = n++;
        }

        PlanNode& f = plan.nodes[n];
        f = PlanNode{};
        f.kind = NodeKind::AuxFader;
        f.stable_id = kAuxFaderIdTag | key;
        f.first_input_edge = e;
        f.input_edge_count = 1;
        f.scratch_buffer = n;
        f.track = b;
        f.main_side = fader_fold(mix, b);
        plan.edges[e++] = PlanEdge{pre[tracks + b], n, 0, kNoDelayLine};
        returns[i] = n++;
    }

    const uint32_t bus = n++;
    const bool mastered = master_chain_active(mix);
    const uint32_t master = mastered ? n++ : bus;
    const uint32_t out = n++;
    PlanNode& bs = plan.nodes[bus];
    bs = PlanNode{};
    bs.kind = NodeKind::BusSum;
    bs.stable_id = kBusSumStableId;
    bs.first_input_edge = e;
    bs.input_edge_count = 0;
    bs.scratch_buffer = bus;
    for (uint32_t t = 0; t < tracks; ++t) {
        if (dest[t] != kNoBus) continue;
        plan.edges[e++] = PlanEdge{last[t], bus, 0, kNoDelayLine};
        ++bs.input_edge_count;
    }
    for (uint32_t i = 0; i < buses; ++i) {
        if (dest[tracks + mix.bus_order[i]] != kNoBus) continue;
        plan.edges[e++] = PlanEdge{returns[i], bus, 0, kNoDelayLine};
        ++bs.input_edge_count;
    }
    // ADR-0244: the Master's chain, between its sum and its fader.
    if (mastered) {
        write_chain(plan, master, e, bus, kMasterChainStableId, 0, ChainStrip::Master, 2,
                    *mix.master_chain);
    }
    PlanNode& hw = plan.nodes[out];
    hw = PlanNode{};
    hw.kind = NodeKind::HardwareOut;
    hw.stable_id = kHardwareOutStableId;
    hw.first_input_edge = e;
    hw.input_edge_count = 1;
    hw.scratch_buffer = out;
    plan.edges[e++] = PlanEdge{master, out, 0, kNoDelayLine};

    // After the HardwareOut, so compensate() knows the Master's latency when
    // it reaches them.
    for (uint32_t i = 0; i < buses; ++i) {
        if (!is_path(mix, i)) continue;
        const uint32_t b = mix.bus_order[i];
        const uint32_t key = mix.bus_keys != nullptr ? mix.bus_keys[b] : b + 1;
        PlanNode& p = plan.nodes[n];
        p = PlanNode{};
        p.kind = NodeKind::PathOut;
        p.stable_id = kPathOutIdTag | key;
        p.first_input_edge = e;
        p.input_edge_count = 1;
        p.scratch_buffer = n;
        p.track = b;
        p.hardware_out = mix.bus_hardware[b];
        if (mix.bus_hardware_width != nullptr) p.hardware_width = mix.bus_hardware_width[b];
        plan.edges[e++] = PlanEdge{returns[i], n, 0, kNoDelayLine};
        ++n;
    }
}

void layout_track_graph(PlaybackPlan& plan, const ChainBinding* chains) {
    layout_mix_graph(plan, chains, MixLayout{});
}

namespace {

// Whether a line still belongs to `pair` from an earlier build: its edge may
// have sound in flight in it.
bool holds_line(const DelayLinePool& pool, uint64_t pair) {
    for (uint32_t i = 0; i < pool.lines(); ++i) {
        if (pool.owner(i) == pair) return true;
    }
    return false;
}

}  // namespace

DelayLinePool::DelayLinePool(uint32_t lines) : owner_(lines, 0), last_used_(lines, 0) {}

void DelayLinePool::begin_build() { ++build_; }

uint32_t DelayLinePool::assign(uint64_t pair) {
    const auto count = static_cast<uint32_t>(owner_.size());
    for (uint32_t i = 0; i < count; ++i) {
        if (owner_[i] == pair) {
            last_used_[i] = build_;
            return i;
        }
    }
    uint32_t best = kNoDelayLine;
    for (uint32_t i = 0; i < count; ++i) {
        if (last_used_[i] == build_) continue;
        if (best == kNoDelayLine || last_used_[i] < last_used_[best]) best = i;
    }
    if (best == kNoDelayLine) return kNoDelayLine;
    owner_[best] = pair;
    last_used_[best] = build_;
    return best;
}

Compensation compensate(PlaybackPlan& plan, uint32_t max_delay_frames, DelayLinePool& pool,
                        uint32_t* track_shortfall) {
    Compensation result;
    pool.begin_build();
    if (track_shortfall) std::fill(track_shortfall, track_shortfall + plan.track_count, 0u);
    // 64-bit: a chain of chains could in principle sum past 2^32 frames.
    std::vector<uint64_t> latency(plan.node_count, 0);
    std::vector<uint64_t> need(plan.edge_count, 0);
    // An aux bus nothing reaches plays silence, and silence needs no delay:
    // its return takes no line from an edge that carries sound. Silence
    // passes through sums and faders only; an insert can play a tail with
    // nothing going in, so whatever follows one is aligned (ADR-0148 ง2).
    std::vector<uint8_t> silent(plan.node_count, 0);
    std::vector<uint8_t> quiet(plan.edge_count, 0);
    uint64_t master_latency = 0;
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        uint64_t max_in = 0;
        if (node.kind == NodeKind::BusSum) {
            // The Master waits for the slowest output path too, so that the
            // Master and every path play the same moment (ADR-0060).
            for (uint32_t pi = ni + 1; pi < plan.node_count; ++pi) {
                const PlanNode& path = plan.nodes[pi];
                if (path.kind != NodeKind::PathOut || path.input_edge_count == 0) continue;
                const uint32_t from = plan.edges[path.first_input_edge].from_node;
                if (from < ni) max_in = std::max(max_in, latency[from]);
            }
        }
        if (node.kind == NodeKind::PathOut) max_in = master_latency;
        bool all_silent = true;
        for (uint32_t k = 0; k < node.input_edge_count; ++k) {
            const uint32_t from = plan.edges[node.first_input_edge + k].from_node;
            max_in = std::max(max_in, latency[from]);
            all_silent = all_silent && silent[from] != 0;
        }
        if (node.kind == NodeKind::AuxSum || node.kind == NodeKind::AuxFader) {
            silent[ni] = all_silent ? 1 : 0;
        }
        for (uint32_t k = 0; k < node.input_edge_count; ++k) {
            const uint32_t ei = node.first_input_edge + k;
            const uint32_t from = plan.edges[ei].from_node;
            need[ei] = max_in - latency[from];
            quiet[ei] = silent[from];
        }
        latency[ni] = max_in + (node.kind == NodeKind::InsertChain ? node.latency_frames : 0);
        if (node.kind == NodeKind::HardwareOut) {
            master_latency = latency[ni];
            result.compensation_frames =
                static_cast<uint32_t>(std::min<uint64_t>(latency[ni], 0xFFFFFFFFu));
        }
    }
    // Lines go to the edges into the bus first, the dry tracks and the
    // returns (and the same edges into an aux), then to the sends: a pool too small for every send still
    // keeps the mix itself aligned (#163 review). Silent edges come last.
    for (int pass = 0; pass < 3; ++pass) {
        for (uint32_t ei = 0; ei < plan.edge_count; ++ei) {
            PlanEdge& edge = plan.edges[ei];
            if (edge.from_node >= plan.node_count || edge.to_node >= plan.node_count) continue;
            const PlanNode& to = plan.nodes[edge.to_node];
            // The strips' own paths, to the BusSum or to the aux they output
            // to, before the sends (ADR-0024 ง6).
            const bool own_path = to.kind == NodeKind::BusSum || edge.send == kNoSend;
            if ((quiet[ei] != 0 ? 2 : own_path ? 0 : 1) != pass) continue;
            const uint64_t pair = edge_pair(plan.nodes[edge.from_node].stable_id, to.stable_id);
            // A silent edge keeps the line it had, aligned: the swap that
            // removed the bus's last send left that send's last frames in
            // it, still to play (ADR-0148 ง2). One that had none takes none.
            if (quiet[ei] != 0 && !holds_line(pool, pair)) {
                edge.delay_frames = 0;
                edge.delay_line = kNoDelayLine;
                continue;
            }
            uint64_t applied = std::min<uint64_t>(need[ei], max_delay_frames);
            if (applied < need[ei]) ++result.clamped_edges;
            uint32_t line = kNoDelayLine;
            if (applied > 0) {
                line = pool.assign(pair);
                if (line == kNoDelayLine) {
                    applied = 0;
                    ++result.undelayed_edges;
                }
            }
            edge.delay_frames = static_cast<uint32_t>(applied);
            edge.delay_line = line;
            const auto short_by = static_cast<uint32_t>(
                std::min<uint64_t>(need[ei] - applied, 0xFFFFFFFFu));
            result.shortfall_frames = std::max(result.shortfall_frames, short_by);
            const PlanNode& from = plan.nodes[edge.from_node];
            const bool track_edge = from.kind == NodeKind::TrackOut || from.kind == NodeKind::TrackFader;
            if (track_shortfall && track_edge && from.track < plan.track_count) {
                track_shortfall[from.track] = std::max(track_shortfall[from.track], short_by);
            }
        }
    }
    plan.compensation_frames = result.compensation_frames;
    plan.compensation_shortfall_frames = result.shortfall_frames;
    plan.undelayed_edges = result.undelayed_edges;
    return result;
}

}  // namespace sonora

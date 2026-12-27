// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio thread's half of PluginClient: ADR-0012 §7.2 on contracts/plugin
// layout 1. Only what runs in the callback lives in this file, so that
// tests/rt_reachability.cmake can check this one object for allocation,
// locks, throws, I/O and any common/platform symbol but wake_all().
#include "tables.h"

#include "sonora/platform/wake.h"

#include <cstdint>
#include <cstring>

namespace sonora::plugin_client {

namespace {

void silence(float* const* out, uint32_t channels, uint32_t frames) noexcept SONORA_RT {
    for (uint32_t c = 0; c < channels; ++c) std::memset(out[c], 0, std::size_t(frames) * sizeof(float));
}

// ADR-0012 §3 and auditor L4: on the first missed block, a linear decay from
// the last sample played to 0 over kFadeFrames, then silence. The position
// carries over blocks, so a quantum under 64 continues the same ramp.
// A node whose chain now leaves more planes than it last played: the new
// ones continue from plane 0 (a mono chain's one side, ADR-0367).
void match_planes(PluginClient::Node& n, uint32_t channels) noexcept SONORA_RT {
    if (n.last_planes == 1) {
        for (uint32_t c = 1; c < channels; ++c) {
            n.last[c] = n.last[0];
            n.fade_from[c] = n.fade_from[0];
        }
    }
    if (channels > n.last_planes) n.last_planes = channels;
}

void fade_out(PluginClient::Node& n, float* const* out, uint32_t channels, uint32_t frames) noexcept SONORA_RT {
    match_planes(n, channels);
    if (n.playing) {
        for (uint32_t c = 0; c < channels; ++c) n.fade_from[c] = n.last[c];
        n.fade_pos = 0;
        n.playing = false;
    }
    for (uint32_t c = 0; c < channels; ++c) {
        float* o = out[c];
        const float from = n.fade_from[c];
        for (uint32_t i = 0; i < frames; ++i) {
            const uint32_t k = n.fade_pos + i + 1;
            o[i] = k < kFadeFrames ? from * (float(kFadeFrames - k) / float(kFadeFrames)) : 0.f;
        }
        n.last[c] = o[frames - 1];
    }
    const uint32_t pos = n.fade_pos + frames;
    n.fade_pos = pos < kFadeFrames ? pos : kFadeFrames;
}

// The first block collected after a miss (or a channel's first) comes in
// linearly to unity, so recovery is not a step (§3). It starts from the gain
// the fade-out had reached: 0 once the fade is over, but a skip shorter than
// kFadeFrames leaves it part way, and a ramp from 0 would drop to 0 in one
// sample (PR #77 RT audit L5).
void ramp_in(const PluginClient::Node& n, float* const* out, uint32_t channels, uint32_t frames) noexcept SONORA_RT {
    const float g0 = float(kFadeFrames - n.fade_pos) / float(kFadeFrames);
    for (uint32_t c = 0; c < channels; ++c)
        for (uint32_t i = 0; i < frames; ++i) out[c][i] *= g0 + (1.f - g0) * (float(i) / float(frames));
}

// The crossfade of a chain edit (ADR-0012, amendment of 2026-11-29): `out`
// holds the new channel's block, `old` the replaced channel's for the same
// input; linear, old to new, ending on the new one's last sample.
void bridge_over(float* const* out, const float* old, uint32_t channels, uint32_t frames,
                 uint32_t stride) noexcept SONORA_RT {
    for (uint32_t c = 0; c < channels; ++c) {
        const float* o = old + std::size_t(c) * stride;
        for (uint32_t i = 0; i < frames; ++i) {
            const float t = float(i + 1) / float(frames);
            out[c][i] = o[i] * (1.f - t) + out[c][i] * t;
        }
    }
}

// Into the authoritative store first, whatever happens to the channel this
// callback: a held change reaches the host from here (hold_param, M2).
void keep(PluginClient::Store& s, const ParamEvent& e) noexcept SONORA_RT {
    if (e.param == plugin::kBypassParam) {
        if (e.instance < plugin::kMaxInstances) s.bypass[e.instance] = e.value;
        return;
    }
    if (const int64_t slot = plugin::param_slot(s.map, e.instance, e.param); slot >= 0)
        s.values[slot] = e.value;
}

}  // namespace

void PluginClient::begin_callback(uint64_t now_ns) noexcept SONORA_RT {
    // Flag first, then load: with detach_clock's store-then-check, both
    // sequentially consistent, a callback either sees null or is seen
    // inside, so the clock is never unmapped under it.
    in_callback_.store(1, std::memory_order_seq_cst);
    cb_clock_ = clock_.load(std::memory_order_seq_cst);
    ++callback_;
    callbacks_seen_.store(callback_, std::memory_order_relaxed);
    budget_left_ = plugin::kValueCopyBudgetBytes;
    submitted_any_ = false;
    // 0 is a period the backend could not stamp with nothing to carry
    // forward: published, it would phase every timer-paced host from epoch
    // 0 (#68 RT audit N2). The clock keeps its last stamp instead.
    if (cb_clock_ && now_ns != 0) plugin::publish_callback_start(*cb_clock_, now_ns);
}

void PluginClient::fade_node(uint32_t node_state, float* const* out, uint32_t channels,
                             uint32_t frames) noexcept SONORA_RT {
    if (frames == 0) return;
    if (node_state >= config_.max_nodes || channels == 0 || channels > config_.max_chain_channels) {
        bad_refs_.store(bad_refs_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        silence(out, channels, frames);
        return;
    }
    Node& node = nodes_[node_state];
    node.silent_blocks.bump();
    fade_out(node, out, channels, frames);
}

void PluginClient::excuse(uint32_t slot, uint32_t channel_generation,
                          uint32_t latency_generation) noexcept SONORA_RT {
    // The command may arrive after the slot went to another host (the epoch
    // rule, H1): that host is not the one pausing.
    if (slot >= config_.max_channels || !plugin::slot_current(slots_[slot].generation, channel_generation)) return;
    slots_[slot].excused.store(kExcusedBit | latency_generation, std::memory_order_relaxed);
}

void PluginClient::end_callback() noexcept SONORA_RT {
    if (submitted_any_ && cb_clock_) {
        plugin::publish_tick(*cb_clock_);
        // Gated off until ADR-0012 Unverified 1 passes on bare metal (A1).
        if (plugin::kHostWakeEnabled) platform::wake_all(cb_clock_->tick);
    }
    cb_clock_ = nullptr;
    in_callback_.store(0, std::memory_order_seq_cst);
}

Outcome PluginClient::process_chain(const InsertChainRef& ref, const float* const* in, float* const* out,
                                    uint32_t frames, const ParamEvent* events,
                                    uint32_t event_count, const float* const* key) noexcept SONORA_RT {
    if (frames == 0) return Outcome::Missed;
    // What the node collects and fades: its output's planes (ADR-0367).
    const uint32_t oc = out_planes(ref);
    if (ref.node_state >= config_.max_nodes ||
        (ref.param_store >= config_.max_stores && ref.param_store != kNoStore) || ref.channels == 0 ||
        ref.channels > config_.max_chain_channels || ref.key_channels > config_.max_chain_channels - ref.channels ||
        oc > config_.max_chain_channels) {
        // Nothing of the node's can be trusted to index with; the plan
        // builder never produces this, so it is counted and nothing else.
        bad_refs_.store(bad_refs_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        silence(out, oc <= config_.max_chain_channels ? oc : ref.channels, frames);
        return Outcome::Missed;
    }
    Node& node = nodes_[ref.node_state];
    // Once per node per callback (code-reviewer M2 on PR #49): a caller
    // that runs the plan per slice of a split block would otherwise see its
    // own submit as a busy host and remove the chain after 8 slices.
    if (node.processed_callback == callback_) {
        node.repeat_calls.bump();
        if (event_count) node.events_dropped.bump(event_count);
        silence(out, oc, frames);
        return Outcome::Missed;
    }
    node.processed_callback = callback_;

    // Input plane c of the region: the signal, then the key.
    const uint32_t planes = ref.channels + ref.key_channels;
    const auto source = [&](uint32_t c) noexcept -> const float* {
        return c < ref.channels ? in[c] : key ? key[c - ref.channels] : nullptr;
    };
    // In place (in[c] == out[d], or a key plane on out[d]): the collect
    // below writes `out` before the submit reads its sources, so they are
    // copied aside first.
    if (frames <= config_.block_frames) {
        bool aliased = false;
        for (uint32_t c = 0; c < planes && !aliased; ++c)
            for (uint32_t d = 0; d < oc && !aliased; ++d) {
                const float* src = source(c);
                const auto i0 = reinterpret_cast<std::uintptr_t>(src);
                const auto o0 = reinterpret_cast<std::uintptr_t>(out[d]);
                const std::uintptr_t bytes = std::uintptr_t(frames) * sizeof(float);
                aliased = src && i0 < o0 + bytes && o0 < i0 + bytes;
            }
        if (aliased) {
            for (uint32_t c = 0; c < planes; ++c) {
                float* copy = alias_scratch_.data() + std::size_t(c) * config_.block_frames;
                if (const float* src = source(c)) std::memcpy(copy, src, std::size_t(frames) * sizeof(float));
                else std::memset(copy, 0, std::size_t(frames) * sizeof(float));
                alias_in_[c] = copy;
            }
            in = alias_in_.data();
            key = alias_in_.data() + ref.channels;
        }
    }

    Store& store = ref.param_store == kNoStore ? *empty_store_ : stores_[ref.param_store];
    if (ref.param_store == kNoStore) {
        if (event_count) node.events_dropped.bump(event_count);
        event_count = 0;
    }
    for (uint32_t i = 0; i < event_count; ++i) keep(store, events[i]);

    // Step 0 (H1): a slot reassigned to another host is never read or
    // written; this is a miss and a fault against the node.
    if (ref.channel_slot >= config_.max_channels ||
        !plugin::slot_current(slots_[ref.channel_slot].generation, ref.channel_generation)) {
        node.generation_faults.bump();
        node.silent_blocks.bump();
        fade_out(node, out, oc, frames);
        return Outcome::Missed;
    }
    Slot& s = slots_[ref.channel_slot];
    if (s.layout.channels != planes || s.layout.out_channels < oc || s.layout.param_slots != store.map.param_slots ||
        frames > s.layout.max_frames) {
        node.shape_faults.bump();
        node.silent_blocks.bump();
        fade_out(node, out, oc, frames);
        return Outcome::Missed;
    }

    // A node now on another channel than last callback (a plan swap to a
    // new host): the old channel's in-flight block is discarded, and the
    // silence this costs is the swap's, not a miss of the new host (M5).
    const bool switched = node.bound_slot != ref.channel_slot || node.bound_generation != ref.channel_generation;
    node.bound_slot = ref.channel_slot;
    node.bound_generation = ref.channel_generation;
    const LastSubmit last = s.last;
    s.last = LastSubmit::None;

    // A Reconfigure excuse ends with the first plan built from a newer
    // latency generation (Reconfigured's), not with the message. Serial
    // arithmetic, so a generation that wrapped is still newer.
    uint64_t excused = s.excused.load(std::memory_order_relaxed);
    if (excused && int32_t(ref.latency_generation - uint32_t(excused)) > 0) {
        s.excused.store(0, std::memory_order_relaxed);
        excused = 0;
    }

    if (s.removed.load(std::memory_order_relaxed)) {
        node.silent_blocks.bump();
        fade_out(node, out, oc, frames);
        return Outcome::Removed;
    }
    // Contracts/plugin, "Frame count": every block is block_frames in v1.
    if (frames != s.eng.block_frames) {
        s.frame_mismatches.bump();
        if (event_count) plugin::hold_param(s.eng);
        node.silent_blocks.bump();
        fade_out(node, out, oc, frames);
        return Outcome::Missed;
    }

    plugin::ChannelHeader& h = *s.header;
    const bool idle = plugin::channel_idle(h, s.eng);

    // A chain edit: the plan names the channel this one replaces, and owns
    // it as it owns ref.channel_slot, so its region stands while this
    // callback runs. Its block for the last callback goes to the scratch;
    // what is played is decided with the new channel's below.
    if (switched && ref.prev_slot != kNoSlot && ref.prev_slot != ref.channel_slot) {
        node.bridge_left = kBridgeBlocks;
        node.warm_left = s.warm_frames;
    } else if (switched) {
        node.warm_left = 0;
    }
    Slot* old = nullptr;
    bool old_idle = false;
    bool old_have = false;
    if (node.bridge_left != 0) {
        if (ref.prev_slot < config_.max_channels &&
            plugin::slot_current(slots_[ref.prev_slot].generation, ref.prev_generation)) {
            Slot& o = slots_[ref.prev_slot];
            const bool fits = o.layout.channels == planes && o.layout.out_channels >= oc && frames <= o.layout.max_frames &&
                              frames == o.eng.block_frames && frames <= config_.block_frames;
            if (fits && !o.removed.load(std::memory_order_relaxed)) old = &o;
        }
        if (old == nullptr) {
            node.bridge_left = 0;
        } else {
            old_idle = plugin::channel_idle(*old->header, old->eng);
            if (old_idle && old->last == LastSubmit::Submitted && old->submitted_callback + 1 == callback_) {
                uint32_t old_bad = 0;
                for (uint32_t c = 0; c < oc; ++c) {
                    old_bad += plugin::collect_output(bridge_scratch_.data() + std::size_t(c) * config_.block_frames,
                                                      plugin::output_plane(old->region, old->layout, c), frames);
                }
                old_have = old_bad == 0;
            }
            old->last = LastSubmit::None;
        }
    }

    // Step 1: the block submitted in the previous callback, if it is
    // complete. A block completed any later is discarded, never played late.
    uint32_t bad = 0;
    bool got = false;
    if (idle && last == LastSubmit::Submitted && s.submitted_callback + 1 == callback_) {
        for (uint32_t c = 0; c < oc; ++c)
            bad += plugin::collect_output(out[c], plugin::output_plane(s.region, s.layout, c), frames);
        got = bad == 0;
    }
    // A re-created host starts on empty delay lines and unsettled detectors:
    // its first blocks are collected and dropped while the old one is heard
    // (ADR-0237, amendment of 2026-12-27). An old one lost meanwhile ends
    // the wait, from the last sample heard, never from a hard splice.
    const bool warming = got && old_have && node.warm_left != 0;
    if (got && !old_have && node.warm_left != 0 && node.playing) {
        for (uint32_t c = 0; c < oc; ++c) {
            float* held = bridge_scratch_.data() + std::size_t(c) * config_.block_frames;
            for (uint32_t i = 0; i < frames; ++i) held[i] = node.last[c];
        }
        old_have = true;
    }
    if (warming) {
        node.warm_left -= frames < node.warm_left ? frames : node.warm_left;
        node.bridge_left = kBridgeBlocks;
        s.collected.bump();
        s.streak_count = 0;
        s.streak.store(0, std::memory_order_relaxed);
    }
    Outcome outcome = Outcome::Collected;
    if (got && !warming) {
        if (old_have) bridge_over(out, bridge_scratch_.data(), oc, frames, config_.block_frames);
        else if (!node.playing) ramp_in(node, out, oc, frames);
        node.bridge_left = 0;
        node.warm_left = 0;
        node.playing = true;
        node.last_planes = oc;
        for (uint32_t c = 0; c < oc; ++c) node.last[c] = out[c][frames - 1];
        s.collected.bump();
        s.streak_count = 0;
        s.streak.store(0, std::memory_order_relaxed);
    } else if (old_have) {
        // The new channel has no block yet, or is still warming: the one it
        // replaces is heard, and neither host is charged a miss for it.
        if (bad) {
            s.nonfinite_samples.bump(bad);
            s.nonfinite_blocks.bump();
        }
        for (uint32_t c = 0; c < oc; ++c) {
            std::memcpy(out[c], bridge_scratch_.data() + std::size_t(c) * config_.block_frames,
                        std::size_t(frames) * sizeof(float));
            node.last[c] = out[c][frames - 1];
        }
        node.playing = true;
        node.last_planes = oc;
    } else {
        outcome = Outcome::Missed;
        if (bad) {
            // The zeroed copy is never played (rt-engineer M4).
            s.nonfinite_samples.bump(bad);
            s.nonfinite_blocks.bump();
        }
        node.silent_blocks.bump();
        fade_out(node, out, oc, frames);
        // The host's miss when it was given a block it has not returned in
        // time, or kept the previous one so long nothing could be given.
        // Not a channel's first callbacks, nor a swap's silent block.
        const bool counted = !switched && (bad || last == LastSubmit::Submitted || last == LastSubmit::Busy);
        if (counted && excused) {
            // The host is re-activating its plugins on request: played and
            // counted as any miss, never toward the removal.
            s.misses.bump();
            s.excused_misses.bump();
        } else if (counted) {
            s.misses.bump();
            ++s.streak_count;
            s.streak.store(s.streak_count, std::memory_order_relaxed);
            if (s.streak_count >= kMaxConsecutiveMisses) {
                // The control thread names the culprit from what it
                // sampled during the streak, kills the host and applies
                // the restart policy (§5.3); nothing more is submitted.
                s.removed.store(1, std::memory_order_release);
                return Outcome::Removed;
            }
        }
    }

    // While the new channel's first block has not come, the old one is
    // given this block too, with no parameter change: what it returns is
    // next callback's sound, or the crossfade's other half.
    if (node.bridge_left != 0) {
        --node.bridge_left;
        if (old_idle) {
            for (uint32_t c = 0; c < planes; ++c) {
                float* dst = plugin::input_plane(old->region, old->layout, c);
                if (const float* src = source(c)) std::memcpy(dst, src, std::size_t(frames) * sizeof(float));
                else std::memset(dst, 0, std::size_t(frames) * sizeof(float));
            }
            plugin::next_block(old->eng);
            plugin::submit_block(*old->header, old->eng, frames);
            old->submitted_callback = callback_;
            old->last = LastSubmit::Submitted;
            submitted_any_ = true;
        }
    }

    // Step 2: never write a slot the host may be reading.
    if (!idle) {
        s.busy_skips.bump();
        if (event_count) plugin::hold_param(s.eng);
        s.last = LastSubmit::Busy;
        return outcome;
    }
    if (s.eng.resync) {
        // A2.2: the store copies of one callback share one budget. A
        // channel's first submit waits for its copy (it plays silence
        // either way); a held change's copy waits and the submit goes on.
        const std::size_t bytes = plugin::value_copy_bytes(s.layout);
        if (bytes <= budget_left_) {
            budget_left_ -= bytes;
            plugin::store_values(h, s.eng, s.table, s.layout, store.values, store.bypass, s.map.instance_count);
        } else if (s.eng.block == 0) {
            s.budget_waits.bump();
            return outcome;
        } else {
            s.resync_deferred.bump();
        }
    }
    for (uint32_t c = 0; c < planes; ++c) {
        float* dst = plugin::input_plane(s.region, s.layout, c);
        if (const float* src = source(c)) std::memcpy(dst, src, std::size_t(frames) * sizeof(float));
        else std::memset(dst, 0, std::size_t(frames) * sizeof(float));
    }
    const uint64_t tag = plugin::next_block(s.eng);
    for (uint32_t i = 0; i < event_count; ++i) {
        const ParamEvent& e = events[i];
        const plugin::ParamChange p{tag, e.instance, e.param, e.offset < frames ? e.offset : frames - 1, e.value};
        if (!plugin::send_param(h, s.eng, s.table, s.map, p)) s.params_refused.bump();
    }
    plugin::submit_block(h, s.eng, frames);
    s.submitted_callback = callback_;
    s.last = LastSubmit::Submitted;
    s.submitted.bump();
    submitted_any_ = true;
    return outcome;
}

void PluginClient::process_tail(const InsertChainRef& ref, const float* const* in, float* const* out,
                                uint32_t frames) noexcept SONORA_RT {
    if (frames == 0 || ref.channels == 0) return;
    const std::size_t bytes = std::size_t(frames) * sizeof(float);
    // The tail of a widened chain plays out both of its sides into the dry
    // signal, the mono input on each (ADR-0367).
    const uint32_t oc = out_planes(ref);
    const auto dry_of = [&](uint32_t c) noexcept { return in[c < ref.channels ? c : ref.channels - 1]; };
    const auto dry = [&]() noexcept {
        for (uint32_t c = 0; c < oc; ++c) {
            const float* d = dry_of(c);
            if (d == nullptr) std::memset(out[c], 0, bytes);
            else if (d != out[c]) std::memmove(out[c], d, bytes);
        }
    };
    if (ref.node_state >= config_.max_nodes || ref.channels > config_.max_chain_channels ||
        oc > config_.max_chain_channels || frames > config_.block_frames) {
        dry();
        return;
    }
    Node& node = nodes_[ref.node_state];
    if (node.processed_callback == callback_) {
        node.repeat_calls.bump();
        dry();
        return;
    }
    node.processed_callback = callback_;
    // The first callback of the plan without the chain: the node still
    // says which channel it last played.
    if (node.bound_slot != kNoSlot) {
        node.bound_slot = kNoSlot;
        node.bound_generation = 0;
        node.bridge_left = 2;
    }
    if (node.bridge_left == 0) {
        dry();
        return;
    }

    // The plan owns ref.prev_slot as it would a binding (ADR-0012,
    // amendment of 2026-11-29), so its region stands while this runs.
    Slot* old = nullptr;
    if (ref.prev_slot < config_.max_channels &&
        plugin::slot_current(slots_[ref.prev_slot].generation, ref.prev_generation)) {
        Slot& o = slots_[ref.prev_slot];
        // A keyed chain's planes past the signal get a silent key below.
        const bool fits = o.layout.channels >= ref.channels && o.layout.out_channels >= oc &&
                          frames <= o.layout.max_frames &&
                          frames == o.eng.block_frames;
        if (fits && !o.removed.load(std::memory_order_relaxed)) old = &o;
    }
    bool have = false;
    if (old != nullptr) {
        if (plugin::channel_idle(*old->header, old->eng) && old->last == LastSubmit::Submitted &&
            old->submitted_callback + 1 == callback_) {
            uint32_t bad = 0;
            for (uint32_t c = 0; c < oc; ++c) {
                bad += plugin::collect_output(bridge_scratch_.data() + std::size_t(c) * config_.block_frames,
                                              plugin::output_plane(old->region, old->layout, c), frames);
            }
            have = bad == 0;
        }
        old->last = LastSubmit::None;
    }

    if (node.bridge_left == 2 && have) {
        // Its block for the last callback is what is heard, and it is given
        // this one: the crossfade's other half. `have` says it is idle. The
        // input goes to the region before `out`, which may be it, is written.
        for (uint32_t c = 0; c < old->layout.channels; ++c) {
            float* dst = plugin::input_plane(old->region, old->layout, c);
            if (c < ref.channels && in[c] != nullptr) std::memcpy(dst, in[c], bytes);
            else std::memset(dst, 0, bytes);
        }
        plugin::next_block(old->eng);
        plugin::submit_block(*old->header, old->eng, frames);
        old->submitted_callback = callback_;
        old->last = LastSubmit::Submitted;
        submitted_any_ = true;
        for (uint32_t c = 0; c < oc; ++c) {
            std::memcpy(out[c], bridge_scratch_.data() + std::size_t(c) * config_.block_frames, bytes);
            node.last[c] = out[c][frames - 1];
        }
        node.playing = true;
        node.last_planes = oc;
        node.bridge_left = 1;
        return;
    }

    // Into the dry input across this block: from the old channel's block,
    // or from the last sample heard when it has none.
    match_planes(node, oc);
    for (uint32_t c = 0; c < oc; ++c) {
        const float* from = bridge_scratch_.data() + std::size_t(c) * config_.block_frames;
        const float held = node.last[c];
        const float* d = dry_of(c);
        float* o = out[c];
        for (uint32_t i = 0; i < frames; ++i) {
            const float t = float(i + 1) / float(frames);
            o[i] = (have ? from[i] : held) * (1.f - t) + (d != nullptr ? d[i] : 0.f) * t;
        }
        node.last[c] = o[frames - 1];
    }
    // "Never played": a chain bound to this node later ramps in from 0.
    node.playing = false;
    node.fade_pos = kFadeFrames;
    node.bridge_left = 0;
}

}  // namespace sonora::plugin_client

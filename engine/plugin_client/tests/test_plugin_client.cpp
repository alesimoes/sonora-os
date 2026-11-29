// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginClient's audio-thread half against a scripted host in this process:
// a real channel region (contracts/plugin layout 1), stepped by hand so that
// every case is exact. tests/test_plugin_client_host.cpp does the same
// against the real sonora-plugin-host process.
//
//   numbering     blocks per channel from 1, with no gaps
//   depth 1       the output is the previous callback's block, bit for bit
//   misses        fade-out of the last sample over 64 frames, then silence;
//                 ramp-in; a late host costs two counted misses
//   removal       8 counted misses remove the channel, culprit from the streak
//   swap (M5)     the switch's silent block fades, ramps, and is not counted
//   H1            a plan naming a reassigned slot reads and writes nothing
//   NaN guard     a non-finite sample makes the block a miss and a fault
//   parameters    tagged with the block submitted; held while the host is
//                 busy, written before the next submit, never early
//   A2.2, A2.5    the per-callback copy budget; stores by index
//   frame count   a callback of another size submits nothing
//   keys          a key reaches the last planes and is never played
#include "client_test_rig.h"

// The other areas, one file each.
void bridge_tests();
void params_tests();
void planes_tests();
void control_tests();

namespace {

void blocks_are_numbered_from_one_and_collected_one_block_later() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    std::vector<float> previous(kBlock);
    for (uint64_t cb = 1; cb <= 20; ++cb) {
        m.fill(cb);
        const Outcome o = rig.step(r, m);
        CHECK(host.h->submitted_block.load() == cb);
        CHECK(host.h->submitted_frames.load() == kBlock);
        CHECK(same(host.input(0), m.in.data(), kBlock));
        if (cb == 1) {
            // Nothing was submitted before: silence, and not the host's miss.
            CHECK(o == Outcome::Missed);
            for (float x : m.out) CHECK(x == 0.f);
        } else if (cb == 2) {
            // The first block played comes in from 0 (ADR-0012 §3).
            CHECK(o == Outcome::Collected);
            for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == previous[i] * (float(i) / float(kBlock)));
        } else {
            CHECK(o == Outcome::Collected);
            CHECK(same(m.out.data(), previous.data(), kBlock));
        }
        previous = m.in;
        host.complete();
    }
    const SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.submitted == 20 && st.collected == 19 && st.misses == 0 && st.streak == 0);
    CHECK(st.latency_frames == kBlock && rig.client.latency_frames(r.channel_slot) == kBlock);
}

void a_miss_fades_the_last_sample_out_and_a_late_host_costs_two() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 4; ++i) {
        rig.step(r, m);
        host.complete();
    }
    CHECK(m.out[kBlock - 1] == 0.5f);
    // The host does not finish this callback's block in time.
    CHECK(rig.step(r, m) == Outcome::Collected);
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const uint32_t k = i + 1;
        const float want = k < kFadeFrames ? 0.5f * (float(kFadeFrames - k) / float(kFadeFrames)) : 0.f;
        CHECK(m.out[i] == want);
    }
    CHECK(m.out[0] == 0.5f * 63.f / 64.f && m.out[kFadeFrames - 1] == 0.f);
    SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.misses == 1 && st.streak == 1 && st.busy_skips == 1);
    const uint64_t submitted = host.h->submitted_block.load();
    // It finishes late: that block is discarded, never played a block late.
    host.complete();
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (float x : m.out) CHECK(x == 0.f);
    CHECK(host.h->submitted_block.load() == submitted + 1);
    st = rig.client.slot_status(r.channel_slot);
    CHECK(st.misses == 2 && st.streak == 2);
    host.complete();
    // Recovery ramps in from 0, and the streak ends.
    CHECK(rig.step(r, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.5f * (float(i) / float(kBlock)));
    CHECK(rig.client.slot_status(r.channel_slot).streak == 0);
}

// The culprit is named by the control thread (SupervisedChain::culprit,
// plugin_client_host_miss), which samples current_instance; the audio
// thread never reads that word (auditor L1 on PR #49).
void eight_misses_remove_the_channel() {
    Rig rig;
    ScriptedHost host(1, {1, 1, 1});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({1, 1, 1}));
    Mono m;
    rig.step(r, m);
    host.complete();
    rig.step(r, m);
    Outcome o = Outcome::Collected;
    int callbacks = 0;
    while (o != Outcome::Removed && callbacks < 20) {
        o = rig.step(r, m);
        ++callbacks;
    }
    CHECK(o == Outcome::Removed);
    CHECK(callbacks == int(kMaxConsecutiveMisses));
    SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.removed && rig.client.removed(r.channel_slot));
    CHECK(st.misses == kMaxConsecutiveMisses && st.streak == kMaxConsecutiveMisses);
    // Removed: silence, nothing more submitted even once the host is idle.
    host.complete();
    const uint64_t submitted = host.h->submitted_block.load();
    for (int i = 0; i < 5; ++i) {
        CHECK(rig.step(r, m) == Outcome::Removed);
        for (float x : m.out) CHECK(x == 0.f);
    }
    CHECK(host.h->submitted_block.load() == submitted);
}

void a_swap_fades_out_ramps_in_and_is_not_a_miss() {
    Rig rig;
    ScriptedHost old_host(1, {0}), new_host(1, {0});
    const plugin::ParamMap map = map_of({0});
    const InsertChainRef old_ref = rig.bind(old_host, 0, 0, 1, map);
    Mono m;
    m.constant(0.25f);
    for (int i = 0; i < 3; ++i) {
        rig.step(old_ref, m);
        old_host.complete();
    }
    // Make-before-break: the new host is Ready, the plan moves the same
    // node (same node state, same store) to the new slot.
    InsertChainRef new_ref = old_ref;
    new_ref.channel_slot = rig.client.acquire_slot();
    new_ref.channel_generation = rig.client.assign(new_ref.channel_slot, new_host.binding());
    CHECK(rig.step(new_ref, m) == Outcome::Missed);
    // Not a hard cut: the node's fade state carried over the swap (M5).
    CHECK(m.out[0] == 0.25f * 63.f / 64.f);
    SlotStatus st = rig.client.slot_status(new_ref.channel_slot);
    CHECK(st.misses == 0 && st.streak == 0 && st.submitted == 1);
    CHECK(new_host.h->submitted_block.load() == 1);
    new_host.complete();
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f * (float(i) / float(kBlock)));
    // The old channel's in-flight block was discarded, its slot untouched.
    CHECK(rig.client.slot_status(old_ref.channel_slot).misses == 0);
}

void a_plan_naming_a_reassigned_slot_reads_and_writes_nothing() {
    Rig rig;
    ScriptedHost first(1, {1}), second(1, {1});
    const plugin::ParamMap map = map_of({1});
    const InsertChainRef stale = rig.bind(first, 0, 0, 1, map);
    Mono m;
    rig.step(stale, m);
    first.complete();
    // The slot is retired and given to another host. A retired plan that
    // still names it (the bug the epoch rule exists to prevent) must see a
    // mismatch, not the new host's data.
    rig.client.retire(stale.channel_slot);
    const uint32_t again = rig.client.acquire_slot();
    CHECK(again == stale.channel_slot);
    const uint32_t gen = rig.client.assign(again, second.binding());
    CHECK(gen != stale.channel_generation);
    second.h->completed_block.store(0);
    float* out = plugin::output_plane(const_cast<void*>(static_cast<const void*>(second.h)),
                                      plugin::make_layout(1, kMaxFrames, 1), 0);
    for (uint32_t i = 0; i < kBlock; ++i) out[i] = 9.f;
    m.constant(0.75f);
    const ParamEvent ev{0, 0, 0, 3.f};
    CHECK(rig.step(stale, m, &ev, 1) == Outcome::Missed);
    for (float x : m.out) CHECK(x != 9.f);
    CHECK(second.h->submitted_block.load() == 0);
    CHECK(second.h->param_write.load() == 0 && second.h->values_seq.load() == 0);
    CHECK(second.input(0)[0] == 0.f);
    CHECK(rig.client.node_status(stale.node_state).generation_faults == 1);
    // Generation 0 is "never assigned" and never current.
    InsertChainRef zero = stale;
    zero.channel_generation = 0;
    CHECK(rig.step(zero, m) == Outcome::Missed);
}

void non_finite_output_is_a_miss_and_a_fault() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(r, m);
        host.complete();
    }
    rig.step(r, m);
    host.complete(1.f, std::numeric_limits<float>::quiet_NaN(), true);
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (float x : m.out) CHECK(std::isfinite(x));
    CHECK(m.out[0] == 0.5f * 63.f / 64.f);
    host.complete(1.f, std::numeric_limits<float>::infinity(), true);
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (float x : m.out) CHECK(std::isfinite(x));
    const SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.nonfinite_samples == 2 && st.nonfinite_blocks == 2);
    CHECK(st.misses == 2 && st.streak == 2);
}

void a_callback_of_another_size_submits_nothing() {
    Rig rig;
    ScriptedHost host(1, {1});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({1}));
    Mono m;
    rig.step(r, m);
    host.complete();
    const ParamEvent ev{0, 0, 0, 0.6f};
    CHECK(rig.step(r, m, &ev, 1, 64) == Outcome::Missed);
    CHECK(host.h->submitted_block.load() == 1);
    CHECK(host.table()[0].load() == 0.f);
    CHECK(rig.client.slot_status(r.channel_slot).frame_mismatches == 1);
    // Held: the next submit copies it in.
    rig.step(r, m);
    CHECK(host.table()[0].load() == 0.6f);
}

// #68 review item 4: a node the session does not run this callback (a
// callback the runner does not take, a silent slot) fades its last sample
// out instead of cutting, and the next block collected ramps in, as after
// a miss. Nothing of the slot is touched and nothing is counted as the
// host's miss.
void a_node_not_run_fades_out_and_ramps_back_in() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 4; ++i) {
        rig.step(r, m);
        host.complete();
    }
    CHECK(m.out[kBlock - 1] == 0.5f);
    const SlotStatus before = rig.client.slot_status(r.channel_slot);
    const uint64_t silent_before = rig.client.node_status(r.node_state).silent_blocks;
    // Two slices of 96 and 32 frames: the fade continues across them.
    std::vector<float> a(96, 9.f), b(32, 9.f);
    float* pa[1] = {a.data()};
    float* pb[1] = {b.data()};
    rig.client.fade_node(r.node_state, pa, 1, 96);
    rig.client.fade_node(r.node_state, pb, 1, 32);
    for (uint32_t i = 0; i < 128; ++i) {
        const uint32_t k = i + 1;
        const float want = k < kFadeFrames ? 0.5f * (float(kFadeFrames - k) / float(kFadeFrames)) : 0.f;
        CHECK((i < 96 ? a[i] : b[i - 96]) == want);
    }
    const SlotStatus after = rig.client.slot_status(r.channel_slot);
    CHECK(after.misses == before.misses && after.submitted == before.submitted);
    CHECK(rig.client.node_status(r.node_state).silent_blocks == silent_before + 2);
    // A node state out of range writes silence and touches nothing.
    std::vector<float> c(16, 9.f);
    float* pc[1] = {c.data()};
    rig.client.fade_node(9999, pc, 1, 16);
    for (float x : c) CHECK(x == 0.f);
    // The next block collected comes in from 0.
    CHECK(rig.step(r, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.5f * (float(i) / float(kBlock)));
}

// PR #77 RT audit L5: a skip shorter than the fade, then a block collected.
// The fade got to 48/64 of the last sample; the ramp-in starts from that
// gain, not from 0, so the output does not drop to 0 in one sample.
void a_short_skip_ramps_in_from_where_the_fade_got_to() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 4; ++i) {
        rig.step(r, m);
        host.complete();
    }
    CHECK(m.out[kBlock - 1] == 0.5f);
    std::vector<float> a(16, 9.f);
    float* pa[1] = {a.data()};
    rig.client.fade_node(r.node_state, pa, 1, 16);
    const float g0 = float(kFadeFrames - 16) / float(kFadeFrames);
    CHECK(a[15] == 0.5f * g0);
    CHECK(rig.step(r, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) {
        CHECK(m.out[i] == 0.5f * (g0 + (1.f - g0) * (float(i) / float(kBlock))));
    }
    CHECK(m.out[0] == a[15]);
}

// Code-reviewer M2 on PR #49: a caller that runs the plan per slice of a
// split block calls a node twice in one callback. The second call must not
// see the first's submit as a busy host (8 slices would remove the chain).
void a_second_call_in_one_callback_touches_nothing() {
    Rig rig;
    ScriptedHost host(1, {1});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({1}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(r, m);
        host.complete();
    }
    for (int cb = 0; cb < 12; ++cb) {
        rig.client.begin_callback(0);
        CHECK(rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0) == Outcome::Collected);
        const ParamEvent ev{0, 0, 0, 0.3f};
        for (int slice = 0; slice < 3; ++slice) {
            std::vector<float> extra(kBlock, 9.f);
            float* ep[1] = {extra.data()};
            CHECK(rig.client.process_chain(r, m.ip, ep, kBlock, &ev, 1) == Outcome::Missed);
            for (float x : extra) CHECK(x == 0.f);
        }
        rig.client.end_callback();
        host.complete();
    }
    const SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(!st.removed && st.misses == 0 && st.busy_skips == 0 && st.frame_mismatches == 0);
    CHECK(host.h->submitted_block.load() == 15);
    const NodeStatus ns = rig.client.node_status(r.node_state);
    CHECK(ns.repeat_calls == 36 && ns.events_dropped == 36);
    CHECK(host.table()[0].load() == 0.f);
}

// Code-reviewer L7: a swap back to a channel the node left a callback ago.
// That slot still remembers its own submit, two callbacks old: the silence
// is the swap's and must not count, which only `switched` decides here.
void a_swap_back_to_the_previous_channel_is_not_a_miss() {
    Rig rig;
    ScriptedHost a(1, {0}), b(1, {0});
    const InsertChainRef ra = rig.bind(a, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(ra, m);
        a.complete();
    }
    InsertChainRef rb = ra;
    rb.channel_slot = rig.client.acquire_slot();
    rb.channel_generation = rig.client.assign(rb.channel_slot, b.binding());
    rig.step(rb, m);
    b.complete();
    CHECK(rig.step(ra, m) == Outcome::Missed);
    CHECK(rig.client.slot_status(ra.channel_slot).misses == 0);
    a.complete();
    CHECK(rig.step(ra, m) == Outcome::Collected);
    CHECK(rig.client.slot_status(rb.channel_slot).misses == 0);
}

}  // namespace

int main() {
    control_tests();
    a_second_call_in_one_callback_touches_nothing();
    planes_tests();
    params_tests();
    a_swap_back_to_the_previous_channel_is_not_a_miss();
    bridge_tests();
    blocks_are_numbered_from_one_and_collected_one_block_later();
    a_miss_fades_the_last_sample_out_and_a_late_host_costs_two();
    eight_misses_remove_the_channel();
    a_swap_fades_out_ramps_in_and_is_not_a_miss();
    a_plan_naming_a_reassigned_slot_reads_and_writes_nothing();
    non_finite_output_is_a_miss_and_a_fault();
    a_callback_of_another_size_submits_nothing();
    a_node_not_run_fades_out_and_ramps_back_in();
    a_short_skip_ramps_in_from_where_the_fade_got_to();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("plugin_client: ok\n");
    return 0;
}

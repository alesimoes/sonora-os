// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_plugin_client: a chain edit bridged from the old channel to the new one, and a removed
// chain played out into the dry signal (ADR-0012, amendment of 2026-11-29).
#include "client_test_rig.h"

namespace {

// ADR-0012, amendment of 2026-11-29: a chain rebuilt by an edit comes on a
// new slot, store and node, its plan naming the channel it replaces. The
// first callback plays the old channel's block and feeds both, the second
// crossfades old to new, and nothing is silent or counted as a miss.
void an_edit_swap_bridges_from_the_old_channel_to_the_new() {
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
    InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
    new_ref.prev_slot = old_ref.channel_slot;
    new_ref.prev_generation = old_ref.channel_generation;

    // K: the old channel's block, whole; both channels given this one.
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
    CHECK(old_host.h->submitted_block.load() == 4);
    CHECK(new_host.h->submitted_block.load() == 1);
    old_host.complete();
    new_host.complete(0.5f);

    // K + 1: old to new across the block.
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float t = float(i + 1) / float(kBlock);
        CHECK(std::fabs(m.out[i] - (0.25f * (1.f - t) + 0.125f * t)) < 1e-6f);
    }
    // The old channel is left alone from here on.
    CHECK(old_host.h->submitted_block.load() == 4);
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.125f);
    CHECK(old_host.h->submitted_block.load() == 4);
    CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);
    CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 0);
    CHECK(rig.client.slot_status(old_ref.channel_slot).misses == 0);
}

// A new host that is late keeps the old one playing, a block at a time, and
// the crossfade comes when its first block does; an old channel that has
// been retired is never read, and the node falls back to its ramp.
void a_bridge_waits_for_the_new_host_and_never_reads_a_retired_slot() {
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
    InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
    new_ref.prev_slot = old_ref.channel_slot;
    new_ref.prev_generation = old_ref.channel_generation;
    for (int k = 0; k < 3; ++k) {
        // The new host has not answered: the old one is heard.
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
        old_host.complete();
    }
    // Its first block came late and is discarded, as any late block; the
    // next one is on time and is crossfaded into.
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
    old_host.complete();
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    CHECK(std::fabs(m.out[kBlock - 1] - 0.125f) < 1e-6f);
    CHECK(m.out[0] > 0.24f);
    CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);

    // Another edit, whose plan names a slot already retired (a plan the
    // builder would not make): its region is not touched.
    ScriptedHost third(1, {0});
    InsertChainRef third_ref = rig.bind(third, 2, 2, 1, map);
    third_ref.prev_slot = old_ref.channel_slot;
    third_ref.prev_generation = old_ref.channel_generation;
    rig.client.retire(old_ref.channel_slot);
    const uint64_t old_blocks = old_host.h->submitted_block.load();
    CHECK(rig.step(third_ref, m) == Outcome::Missed);
    CHECK(old_host.h->submitted_block.load() == old_blocks);
    third.complete();
    CHECK(rig.step(third_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f * (float(i) / float(kBlock)));
}

// A host that dies in the middle of a bridge. The old one: its block never
// comes, the new one's is played as it is, nothing waits. The new one: the
// old keeps playing for kBridgeBlocks callbacks, then fades out as any
// miss does, and from there the new host's misses are counted.
void a_host_that_dies_in_a_bridge_stalls_nothing() {
    {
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
        InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
        new_ref.prev_slot = old_ref.channel_slot;
        new_ref.prev_generation = old_ref.channel_generation;
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        // The old host is gone before its next block.
        new_host.complete(0.5f);
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.125f);
        CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);
    }
    {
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
        InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
        new_ref.prev_slot = old_ref.channel_slot;
        new_ref.prev_generation = old_ref.channel_generation;
        // The new host never answers its first block.
        for (uint32_t k = 0; k < kBridgeBlocks; ++k) {
            CHECK(rig.step(new_ref, m) == Outcome::Collected);
            for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
            old_host.complete();
        }
        CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 0);
        CHECK(rig.step(new_ref, m) == Outcome::Missed);
        CHECK(m.out[0] == 0.25f * 63.f / 64.f);
        CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 1);
        const uint64_t old_blocks = old_host.h->submitted_block.load();
        rig.step(new_ref, m);
        CHECK(old_host.h->submitted_block.load() == old_blocks);
    }
}

// The last insert removed (process_tail): the host's last block is heard
// whole, it is given one more, and that one is crossfaded into the dry
// input; then the node is the input. No block is silent and none is a miss.
void a_removed_chain_is_played_out_into_the_dry_signal() {
    Rig rig;
    ScriptedHost host(1, {0});
    const plugin::ParamMap map = map_of({0});
    const InsertChainRef ref = rig.bind(host, 0, 0, 1, map);
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(ref, m);
        host.complete(0.5f);
    }
    const InsertChainRef tail = tail_of(ref);
    // The channel's first callback had nothing to collect: that one is its.
    const uint64_t silent = rig.client.node_status(ref.node_state).silent_blocks;
    rig.tail(tail, m);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
    CHECK(host.h->submitted_block.load() == 4);
    CHECK(same(host.input(0), m.in.data(), kBlock));
    host.complete(0.5f);
    rig.tail(tail, m);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float t = float(i + 1) / float(kBlock);
        CHECK(std::fabs(m.out[i] - (0.25f * (1.f - t) + 0.5f * t)) < 1e-6f);
    }
    CHECK(host.h->submitted_block.load() == 4);
    for (int k = 0; k < 3; ++k) {
        m.fill(uint64_t(k));
        rig.tail(tail, m);
        CHECK(same(m.out.data(), m.in.data(), kBlock));
    }
    CHECK(host.h->submitted_block.load() == 4);
    CHECK(rig.client.node_status(ref.node_state).silent_blocks == silent);
    CHECK(rig.client.slot_status(ref.channel_slot).misses == 0);
}

// A tail whose host has no block (it died, or is late) or whose slot was
// retired: the last sample heard is crossfaded into the dry input in that
// same callback, the region is not touched, and nothing waits. In place too.
void a_tail_with_no_host_block_fades_from_the_last_sample() {
    for (int retired = 0; retired < 2; ++retired) {
        Rig rig;
        ScriptedHost host(1, {0});
        const plugin::ParamMap map = map_of({0});
        const InsertChainRef ref = rig.bind(host, 0, 0, 1, map);
        Mono m;
        m.constant(0.5f);
        for (int i = 0; i < 3; ++i) {
            rig.step(ref, m);
            host.complete(0.5f);
        }
        // Its fourth block is never completed.
        rig.step(ref, m);
        CHECK(m.out[kBlock - 1] == 0.25f);
        if (retired) rig.client.retire(ref.channel_slot);
        const uint64_t blocks = host.h->submitted_block.load();
        const InsertChainRef tail = tail_of(ref);
        const uint64_t silent = rig.client.node_status(ref.node_state).silent_blocks;
        // In place: the input plane is the output plane.
        std::vector<float> io(kBlock, 0.5f);
        const float* ip[1] = {io.data()};
        float* op[1] = {io.data()};
        rig.client.begin_callback(0);
        rig.client.process_tail(tail, ip, op, kBlock);
        rig.client.end_callback();
        for (uint32_t i = 0; i < kBlock; ++i) {
            const float t = float(i + 1) / float(kBlock);
            CHECK(std::fabs(io[i] - (0.25f * (1.f - t) + 0.5f * t)) < 1e-6f);
        }
        rig.tail(tail, m);
        CHECK(same(m.out.data(), m.in.data(), kBlock));
        CHECK(host.h->submitted_block.load() == blocks);
        CHECK(rig.client.node_status(ref.node_state).silent_blocks == silent);
    }
}
// ADR-0237, amendment of 2026-12-27: a re-created host is fed but not heard
// until its warm_frames have come back, then crossfaded into.
InsertChainRef bind_warm(Rig& rig, ScriptedHost& host, uint32_t warm_frames, const plugin::ParamMap& map,
                         const InsertChainRef& old_ref) {
    InsertChainRef r;
    r.channel_slot = rig.client.acquire_slot();
    rig.client.reset_store(1, map, nullptr, nullptr);
    rig.client.reset_node(1);
    ChannelBinding b = host.binding();
    b.warm_frames = warm_frames;
    r.channel_generation = rig.client.assign(r.channel_slot, b);
    r.param_store = 1;
    r.node_state = 1;
    r.channels = 1;
    r.prev_slot = old_ref.channel_slot;
    r.prev_generation = old_ref.channel_generation;
    return r;
}

void a_warming_host_is_not_heard_until_it_has_settled() {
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
    // Two blocks and a part of one: three are dropped.
    const InsertChainRef new_ref = bind_warm(rig, new_host, 2 * kBlock + 1, map, old_ref);
    for (int k = 0; k < 4; ++k) {
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
        old_host.complete();
        new_host.complete(k < 3 ? 0.f : 0.5f);
    }
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float t = float(i + 1) / float(kBlock);
        CHECK(std::fabs(m.out[i] - (0.25f * (1.f - t) + 0.125f * t)) < 1e-6f);
    }
    const uint64_t old_blocks = old_host.h->submitted_block.load();
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.125f);
    CHECK(old_host.h->submitted_block.load() == old_blocks);
    CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);
    CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 0);
}

void an_old_host_lost_while_the_new_one_warms_does_not_click() {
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
    const InsertChainRef new_ref = bind_warm(rig, new_host, 100 * kBlock, map, old_ref);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    // The old host never answers again.
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float t = float(i + 1) / float(kBlock);
        CHECK(std::fabs(m.out[i] - (0.25f * (1.f - t) + 0.125f * t)) < 1e-6f);
    }
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.125f);
}

}  // namespace

void bridge_tests() {
    a_warming_host_is_not_heard_until_it_has_settled();
    an_old_host_lost_while_the_new_one_warms_does_not_click();
    an_edit_swap_bridges_from_the_old_channel_to_the_new();
    a_bridge_waits_for_the_new_host_and_never_reads_a_retired_slot();
    a_host_that_dies_in_a_bridge_stalls_nothing();
    a_removed_chain_is_played_out_into_the_dry_signal();
    a_tail_with_no_host_block_fades_from_the_last_sample();
}

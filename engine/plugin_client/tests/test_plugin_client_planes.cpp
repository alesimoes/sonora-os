// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_plugin_client: what is submitted and collected: in place, keyed, and the clock tick.
#include "client_test_rig.h"

namespace {

void the_clock_ticks_only_after_a_submit() {
    Rig rig;
    alignas(64) unsigned char clock_mem[sizeof(plugin::ClockHeader)] = {};
    plugin::ClockHeader* clock = plugin::init_clock(clock_mem, 48000, kBlock, plugin::default_wake_mode());
    CHECK(clock->wake_mode == uint32_t(plugin::WakeMode::Timer));
    rig.client.attach_clock(clock);
    rig.client.begin_callback(1234);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 1234 && clock->tick.load() == 0);
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    rig.client.begin_callback(5678);
    rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 5678 && clock->tick.load() == 1);
}

// #68 RT audit N2: a period the backend could not stamp, with no earlier
// stamp to carry forward, reaches begin_callback as 0. Published, it would
// phase every timer-paced host from epoch 0. The clock keeps its last stamp.
void an_unstamped_callback_publishes_nothing() {
    Rig rig;
    alignas(64) unsigned char clock_mem[sizeof(plugin::ClockHeader)] = {};
    plugin::ClockHeader* clock = plugin::init_clock(clock_mem, 48000, kBlock, plugin::default_wake_mode());
    rig.client.attach_clock(clock);
    const uint64_t initial = clock->callback_ns.load();
    rig.client.begin_callback(0);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == initial);
    rig.client.begin_callback(9000);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 9000);
    rig.client.begin_callback(0);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 9000);
    CHECK(rig.client.callbacks() == 3);
}

// Code-reviewer M2: an in-place node (in[c] == out[c]). The host must get
// this callback's input, not the previous output the collect wrote over it.
void an_in_place_node_submits_its_input_not_its_output() {
    Rig rig;
    ScriptedHost a(2, {0}), b(2, {0});
    const InsertChainRef ra = rig.bind(a, 0, 0, 2, map_of({0}));
    const InsertChainRef rb = rig.bind(b, 1, 1, 2, map_of({0}));
    std::vector<float> buf_l(kBlock), buf_r(kBlock), in_l(kBlock), in_r(kBlock), out_l(kBlock), out_r(kBlock);
    for (uint64_t cb = 1; cb <= 12; ++cb) {
        for (uint32_t i = 0; i < kBlock; ++i) {
            in_l[i] = buf_l[i] = float(int((cb * 131 + i) % 97) - 48) / 64.f;
            in_r[i] = buf_r[i] = -in_l[i] * 0.5f;
        }
        // Node a in place; node b with separate buffers, the reference.
        float* inplace[2] = {buf_l.data(), buf_r.data()};
        // The right plane crossed over: in[1] is out[0]'s buffer too.
        float* crossed_out[2] = {buf_r.data(), buf_l.data()};
        const float* separate_in[2] = {in_l.data(), in_r.data()};
        float* separate_out[2] = {out_l.data(), out_r.data()};
        rig.client.begin_callback(0);
        rig.client.process_chain(ra, inplace, cb % 2 ? inplace : crossed_out, kBlock, nullptr, 0);
        rig.client.process_chain(rb, separate_in, separate_out, kBlock, nullptr, 0);
        rig.client.end_callback();
        CHECK(same(a.input(0), in_l.data(), kBlock) && same(a.input(1), in_r.data(), kBlock));
        if (cb % 2) CHECK(same(buf_l.data(), out_l.data(), kBlock) && same(buf_r.data(), out_r.data(), kBlock));
        else CHECK(same(buf_r.data(), out_l.data(), kBlock) && same(buf_l.data(), out_r.data(), kBlock));
        a.complete(0.5f);
        b.complete(0.5f);
    }
}

// ADR-0012 amendment 2026-11-01: a keyed chain's region is signal + key
// channels, the key last. The node names the split; the key reaches the key
// input planes, and only the signal planes are collected. Before it, a
// keyed slot was a shape fault for a signal-only ref, and a ref counting
// the key as signal played the key's output plane and took `in[1]` as key.
void a_keyed_chain_submits_the_key_last_and_plays_only_the_signal() {
    Rig rig;
    ScriptedHost host(2, {0});  // mono signal + mono key
    InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    r.key_channels = 1;
    std::vector<float> in(kBlock), key(kBlock), out(kBlock), spare(kBlock, 3.f), prev_key(kBlock);
    const float* ip[2] = {in.data(), spare.data()};  // a stray second plane is never the key
    const float* kp[1] = {key.data()};
    float* op[2] = {out.data(), spare.data()};
    for (uint64_t cb = 1; cb <= 6; ++cb) {
        for (uint32_t i = 0; i < kBlock; ++i) {
            in[i] = float(int((cb * 37 + i) % 50) - 25) / 64.f;
            key[i] = float(int((cb * 53 + i) % 40) - 20) / 32.f;
        }
        rig.client.begin_callback(0);
        const Outcome o = rig.client.process_chain(r, ip, op, kBlock, nullptr, 0, kp);
        rig.client.end_callback();
        CHECK(same(host.input(0), in.data(), kBlock));
        CHECK(same(host.input(1), key.data(), kBlock));
        if (cb >= 3) CHECK(o == Outcome::Collected && same(out.data(), prev_key.data(), kBlock));
        for (float x : out) CHECK(x != 9.f);
        for (float x : spare) CHECK(x == 3.f);
        prev_key = key;
        host.complete_keyed(1, 9.f);
    }
    const NodeStatus ns = rig.client.node_status(r.node_state);
    CHECK(ns.shape_faults == 0);
    CHECK(rig.client.slot_status(r.channel_slot).collected == 5);

    // No key planes: the key is silence, not whatever follows `in`.
    rig.client.begin_callback(0);
    rig.client.process_chain(r, ip, op, kBlock, nullptr, 0);
    rig.client.end_callback();
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(host.input(1)[i] == 0.f);
    host.complete_keyed(1, 9.f);

    // A split that is not the slot's is a shape fault: nothing submitted.
    const uint64_t before = host.h->submitted_block.load();
    InsertChainRef wrong = r;
    wrong.key_channels = 0;
    rig.client.begin_callback(0);
    CHECK(rig.client.process_chain(wrong, ip, op, kBlock, nullptr, 0, kp) == Outcome::Missed);
    rig.client.end_callback();
    CHECK(rig.client.node_status(r.node_state).shape_faults == 1);
    CHECK(host.h->submitted_block.load() == before);
}

// The key aliasing the node's output (a key bus summed into the buffer the
// node writes): the host gets this callback's key, not the output the
// collect wrote over it.
void a_key_aliasing_the_output_is_submitted_before_the_collect() {
    Rig rig;
    ScriptedHost host(2, {0});
    InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    r.key_channels = 1;
    std::vector<float> in(kBlock, 0.125f), buf(kBlock), want(kBlock);
    const float* ip[1] = {in.data()};
    const float* kp[1] = {buf.data()};
    float* op[1] = {buf.data()};
    for (uint64_t cb = 1; cb <= 6; ++cb) {
        for (uint32_t i = 0; i < kBlock; ++i) want[i] = buf[i] = float(int((cb * 71 + i) % 30) - 15) / 16.f;
        rig.client.begin_callback(0);
        rig.client.process_chain(r, ip, op, kBlock, nullptr, 0, kp);
        rig.client.end_callback();
        CHECK(same(host.input(1), want.data(), kBlock));
        CHECK(same(host.input(0), in.data(), kBlock));
        host.complete_keyed(1, 9.f);
    }
}

}  // namespace

void planes_tests() {
    an_in_place_node_submits_its_input_not_its_output();
    a_keyed_chain_submits_the_key_last_and_plays_only_the_signal();
    a_key_aliasing_the_output_is_submitted_before_the_collect();
    the_clock_ticks_only_after_a_submit();
    an_unstamped_callback_publishes_nothing();
}

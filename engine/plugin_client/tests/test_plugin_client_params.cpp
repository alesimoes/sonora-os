// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_plugin_client: parameter changes, their stores and the per-callback copy budget.
#include "client_test_rig.h"

namespace {

void parameters_are_tagged_held_and_never_early() {
    Rig rig;
    ScriptedHost host(1, {4});
    const plugin::ParamMap map = map_of({4});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map);
    Mono m;
    // First submit: the store is copied in before it (values_seq 1).
    rig.step(r, m);
    CHECK(host.h->values_seq.load() == 1);
    host.complete();
    host.replaced.clear();

    // Sent in a callback that submits: table first, ring entry tagged with
    // the block submitted in the same callback, at its offset.
    const ParamEvent a{0, 2, 40, 0.5f};
    rig.step(r, m, &a, 1);
    CHECK(host.table()[2].load() == 0.5f);
    CHECK(host.h->param_write.load() == 1);
    host.complete();
    CHECK(host.delivered.size() == 1 && host.delivered[0].block == host.h->submitted_block.load() &&
          host.delivered[0].offset == 40 && host.delivered[0].value == 0.5f);
    CHECK(host.replaced.empty());

    // The host is busy: nothing reaches the region, not the table, the
    // ring nor values_seq (rt-engineer M2, auditor L5) ...
    rig.step(r, m);  // submits; the host does not complete it
    const uint32_t seq = host.h->values_seq.load();
    const uint32_t written = host.h->param_write.load();
    const ParamEvent b{0, 1, 7, 0.25f};
    rig.step(r, m, &b, 1);
    CHECK(host.table()[1].load() == 0.f);
    CHECK(host.h->param_write.load() == written && host.h->values_seq.load() == seq);
    CHECK(rig.client.slot_status(r.channel_slot).busy_skips == 1);
    // ... and the next submit copies the store in first: the host gets the
    // value at offset 0 of the next block, late by the skip, never early.
    host.complete();
    host.replaced.clear();
    rig.step(r, m);
    CHECK(host.table()[1].load() == 0.25f);
    CHECK(host.h->values_seq.load() == seq + 1);
    host.complete();
    CHECK(host.replaced.size() == 1 && host.replaced[0].param == 1 && host.replaced[0].value == 0.25f);

    // Bypass rides in the same path.
    const ParamEvent bp{0, plugin::kBypassParam, 0, 1.f};
    rig.step(r, m, &bp, 1);
    CHECK(host.h->bypass[0].load() == 1.f);

    // An offset past the block is clamped to its last frame.
    const ParamEvent late{0, 3, 1000, 0.1f};
    host.complete();
    rig.step(r, m, &late, 1);
    host.complete();
    CHECK(!host.delivered.empty() && host.delivered.back().offset == kBlock - 1);
}

void the_first_submit_copies_wait_for_the_callback_budget() {
    ClientConfig cfg;
    Rig rig(cfg);
    // Three chains of 6000 parameters: 24 KiB of table each, against the
    // 64 KiB a callback may copy (A2.2). The third waits one callback.
    std::vector<ScriptedHost*> hosts;
    std::vector<InsertChainRef> refs;
    ScriptedHost h0(1, {6000}), h1(1, {6000}), h2(1, {6000});
    for (ScriptedHost* h : {&h0, &h1, &h2}) {
        refs.push_back(rig.bind(*h, uint32_t(refs.size()), uint32_t(refs.size()), 1, map_of({6000})));
        hosts.push_back(h);
    }
    CHECK(2 * plugin::value_copy_bytes(plugin::make_layout(1, kMaxFrames, 6000)) <= plugin::kValueCopyBudgetBytes);
    CHECK(3 * plugin::value_copy_bytes(plugin::make_layout(1, kMaxFrames, 6000)) > plugin::kValueCopyBudgetBytes);
    Mono m;
    rig.client.begin_callback(0);
    for (const InsertChainRef& r : refs) rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(h0.h->submitted_block.load() == 1 && h1.h->submitted_block.load() == 1);
    CHECK(h2.h->submitted_block.load() == 0 && h2.h->values_seq.load() == 0);
    CHECK(rig.client.slot_status(refs[2].channel_slot).budget_waits == 1);
    for (ScriptedHost* h : hosts) h->complete();
    rig.client.begin_callback(0);
    for (const InsertChainRef& r : refs) rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(h2.h->submitted_block.load() == 1 && h2.h->values_seq.load() == 1);
    // The wait was not the host's miss.
    CHECK(rig.client.slot_status(refs[2].channel_slot).misses == 0);
}

void stores_are_addressed_by_the_node_s_index() {
    Rig rig;
    ScriptedHost a(1, {2}), b(1, {2});
    const plugin::ParamMap map = map_of({2});
    const InsertChainRef ra = rig.bind(a, 3, 0, 1, map);
    const InsertChainRef rb = rig.bind(b, 5, 1, 1, map);
    Mono m;
    const ParamEvent ev{0, 1, 0, 0.9f};
    rig.client.begin_callback(0);
    rig.client.process_chain(ra, m.ip, m.op, kBlock, &ev, 1);
    rig.client.process_chain(rb, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(a.table()[1].load() == 0.9f);
    CHECK(b.table()[1].load() == 0.f);
    // A new host for chain A copies store 3 in on its first submit.
    ScriptedHost a2(1, {2});
    InsertChainRef ra2 = ra;
    ra2.channel_slot = rig.client.acquire_slot();
    ra2.channel_generation = rig.client.assign(ra2.channel_slot, a2.binding());
    rig.step(ra2, m);
    CHECK(a2.table()[1].load() == 0.9f);
    // An index past the table is counted, never followed.
    InsertChainRef wild = ra;
    wild.param_store = 1000;
    CHECK(rig.step(wild, m) == Outcome::Missed);
}

// PR #48's sentinel: a chain with no parameters runs with no store.
void a_chain_without_parameters_runs_with_no_store() {
    Rig rig;
    ScriptedHost host(1, {0});
    InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    r.param_store = kNoStore;
    Mono m;
    m.constant(0.25f);
    const ParamEvent ev{0, plugin::kBypassParam, 0, 1.f};
    for (int i = 0; i < 3; ++i) {
        rig.step(r, m, &ev, 1);
        host.complete();
    }
    CHECK(rig.step(r, m) == Outcome::Collected && m.out[kBlock - 1] == 0.25f);
    CHECK(host.h->bypass[0].load() == 0.f);
    CHECK(rig.client.node_status(r.node_state).events_dropped == 3);
    // A chain WITH a table cannot run on no store: a shape fault.
    ScriptedHost with(1, {2});
    InsertChainRef rw = rig.bind(with, 1, 1, 1, map_of({2}));
    rw.param_store = kNoStore;
    CHECK(rig.step(rw, m) == Outcome::Missed);
    CHECK(rig.client.node_status(rw.node_state).shape_faults == 1 && with.h->submitted_block.load() == 0);
}

}  // namespace

void params_tests() {
    a_chain_without_parameters_runs_with_no_store();
    parameters_are_tagged_held_and_never_early();
    the_first_submit_copies_wait_for_the_callback_budget();
    stores_are_addressed_by_the_node_s_index();
}

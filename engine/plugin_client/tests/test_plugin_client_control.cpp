// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_plugin_client: the control thread's half: slots, sizes, the clock, the supervisor.
#include "client_test_rig.h"

namespace {

// Code-reviewer L5: retire() moves the generation at once, so a plan still
// naming the slot misses before the region behind it is released.
void retire_moves_the_generation() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    rig.step(r, m);
    host.complete();
    rig.client.retire(r.channel_slot);
    CHECK(rig.client.slot_status(r.channel_slot).generation != r.channel_generation);
    const uint64_t submitted = host.h->submitted_block.load();
    CHECK(rig.step(r, m) == Outcome::Missed);
    CHECK(host.h->submitted_block.load() == submitted);
    CHECK(rig.client.node_status(r.node_state).generation_faults == 1);
}

// Auditor L2: what the audio thread indexes with is clamped where it enters.
void sizes_from_the_control_thread_are_clamped() {
    ClientConfig cfg;
    cfg.max_channels = 2;
    cfg.max_stores = 1;
    cfg.max_nodes = 1;
    cfg.store_slots = 1u << 20;
    PluginClient client(cfg);
    CHECK(client.config().store_slots == plugin::kMaxParamsPerChain);
    ScriptedHost host(1, {1});
    ChannelBinding b = host.binding();
    b.map.instance_count = 99;
    const uint32_t slot = client.acquire_slot();
    InsertChainRef r;
    r.channel_slot = slot;
    r.channel_generation = client.assign(slot, b);
    r.param_store = kNoStore;
    r.node_state = 0;
    r.channels = 1;
    Mono m;
    // A table the store does not have: a shape fault, no crash.
    client.begin_callback(0);
    CHECK(client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0) == Outcome::Missed);
    client.end_callback();
}

// Code-reviewer M1, auditor L3: the clock is never unmapped under a
// callback. detach_clock waits for a callback in progress to leave.
void detach_clock_waits_for_the_callback_in_progress() {
    Rig rig;
    alignas(64) unsigned char clock_mem[sizeof(plugin::ClockHeader)] = {};
    plugin::ClockHeader* clock = plugin::init_clock(clock_mem, 48000, kBlock, plugin::WakeMode::Timer);
    rig.client.attach_clock(clock);
    CHECK(rig.client.detach_clock(10));  // no callback: at once
    rig.client.attach_clock(clock);
    rig.client.begin_callback(7);
    std::atomic<int> detached{-1};
    std::thread control([&] { detached.store(rig.client.detach_clock(2000) ? 1 : 0); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(detached.load() == -1);  // still inside: it waits
    rig.client.end_callback();
    control.join();
    CHECK(detached.load() == 1);
    // After a detach the callback runs unclocked.
    rig.client.begin_callback(99);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 7);
    // A callback that never leaves: detach gives up and says so.
    rig.client.attach_clock(clock);
    rig.client.begin_callback(8);
    CHECK(!rig.client.detach_clock(20));
    rig.client.end_callback();
}

// Code-reviewer L4: a supervisor whose quantum is not the client's would
// fault every host on every block; it refuses before starting anything.
void the_supervisor_refuses_another_block_size() {
    ClientConfig cfg;
    cfg.max_channels = cfg.max_stores = cfg.max_nodes = 1;
    cfg.store_slots = 16;
    cfg.block_frames = 128;
    PluginClient client(cfg);
    SupervisorConfig s;
    s.host_path = "/nonexistent/sonora-plugin-host";
    s.block_frames = 256;
    HostSupervisor sup(s, client);
    CHECK(!sup.ok() && sup.why().find("block") != std::string::npos);
}

#ifdef __linux__
// Code-reviewer L3: a host that prints a valid --version line and then
// hangs is killed, reaped, and refused: the timeout is the failure.
void a_version_check_that_hangs_is_refused() {
    const std::string script = "/tmp/sonora-test-hanging-host-" + std::to_string(platform::current_process_id());
    {
        std::ofstream f(script);
        f << "#!/bin/sh\necho 'sonora-plugin-host layout " << plugin::kLayoutVersion << " clock "
          << plugin::kClockLayoutVersion << "'\nexec sleep 30\n";
    }
    ::chmod(script.c_str(), 0700);
    ClientConfig cfg;
    cfg.max_channels = cfg.max_stores = cfg.max_nodes = 1;
    cfg.store_slots = 16;
    PluginClient client(cfg);
    SupervisorConfig s;
    s.host_path = script;
    const auto t0 = std::chrono::steady_clock::now();
    {
        HostSupervisor sup(s, client);
        CHECK(!sup.ok() && sup.why().find("did not exit") != std::string::npos);
    }
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(20));
    std::remove(script.c_str());
}
#endif

}  // namespace

void control_tests() {
    the_supervisor_refuses_another_block_size();
#ifdef __linux__
    a_version_check_that_hangs_is_refused();
#endif
    retire_moves_the_generation();
    sizes_from_the_control_thread_are_clamped();
    detach_clock_waits_for_the_callback_in_progress();
}

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reconfigure excuse (host_control.h, "Reconfigure"; rt-engineer M4 on
// PR #51): while a host re-activates its plugins, the blocks its slot does
// not collect fade, play silence and are counted, but never remove it.
//
//   excused      misses played and counted, the slot not removed after 8
//   plan swap    a plan from a newer latency_generation ends it; the same
//                or an older one does not
//   generation   an excuse for a slot of another host is ignored
//   kill         end_excuse() and assign() end it
//   timeout      (Linux) no Reconfigured within kReconfigureTimeoutMs: the
//                supervisor kills the host and the excuse ends with it; a
//                Reconfigured in time cancels the deadline and moves the
//                chain's latency_generation
//
// The audio thread's half runs against a channel region stepped by hand, as
// in test_plugin_client.cpp. The timeout scenario's host is this binary
// (SONORA_FAKE_HOST), and its clock is the now_ms the test passes, so the
// 10 s are never waited for.
#include "sonora/platform/process.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_client/plugin_client.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef __linux__
#include "sonora/platform/ipc.h"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

using namespace sonora;
using namespace sonora::plugin_client;
namespace pc = sonora::plugin::control;

namespace {

constexpr uint32_t kBlock = 128;
constexpr uint32_t kMaxFrames = 256;

static_assert(!plugin::kHostWakeEnabled, "the wake ships gated off (ADR-0012 §1.4)");

// A mono channel region with no parameters, the host's side driven by hand.
class ScriptedHost {
public:
    ScriptedHost() {
        const uint32_t none = 0;
        map_ = plugin::make_param_map(&none, 1);
        layout_ = plugin::make_layout(1, kMaxFrames, map_.param_slots);
        bytes_ = plugin::align_up(layout_.region_size, plugin::kCacheLine);
        base_ = std::aligned_alloc(plugin::kCacheLine, bytes_);
        std::memset(base_, 0, bytes_);
        h = plugin::init_header(base_, layout_, 48000, kBlock, 1, &none, 0);
    }
    ~ScriptedHost() { std::free(base_); }
    ScriptedHost(const ScriptedHost&) = delete;
    ScriptedHost& operator=(const ScriptedHost&) = delete;

    ChannelBinding binding() const { return {base_, layout_, map_, kBlock}; }
    const plugin::ParamMap& map() const { return map_; }

    // out = in for the submitted block.
    void complete() {
        const uint64_t block = h->submitted_block.load(std::memory_order_acquire);
        if (block == h->completed_block.load()) return;
        std::memcpy(plugin::output_plane(base_, layout_, 0), plugin::input_plane(base_, layout_, 0),
                    kBlock * sizeof(float));
        h->completed_block.store(block, std::memory_order_release);
    }

    plugin::ChannelHeader* h = nullptr;

private:
    plugin::ParamMap map_;
    plugin::Layout layout_;
    std::size_t bytes_ = 0;
    void* base_ = nullptr;
};

struct Rig {
    PluginClient client;
    std::vector<float> in = std::vector<float>(kBlock, 0.5f), out = std::vector<float>(kBlock);
    const float* ip[1];
    float* op[1];
    Rig() : client(config()) {
        ip[0] = in.data();
        op[0] = out.data();
    }
    static ClientConfig config() {
        ClientConfig c;
        c.max_channels = 4;
        c.max_stores = 2;
        c.max_nodes = 2;
        return c;
    }
    // A host on a fresh slot, playing at unity past its ramp-in, a block in
    // flight, the plan built from latency generation 1.
    InsertChainRef bind(ScriptedHost& host) {
        const uint32_t slot = client.acquire_slot();
        client.reset_store(0, host.map(), nullptr, nullptr);
        client.reset_node(0);
        InsertChainRef r;
        r.channel_slot = slot;
        r.channel_generation = client.assign(slot, host.binding());
        r.param_store = 0;
        r.node_state = 0;
        r.channels = 1;
        r.latency_generation = 1;
        step(r);
        for (int i = 0; i < 2; ++i) {
            host.complete();
            CHECK(step(r) == Outcome::Collected);
        }
        CHECK(out[kBlock - 1] == 0.5f);
        return r;
    }
    Outcome step(const InsertChainRef& r) {
        client.begin_callback(0);
        const Outcome o = client.process_chain(r, ip, op, kBlock, nullptr, 0);
        client.end_callback();
        return o;
    }
    bool silent() const {
        for (float x : out)
            if (x != 0.f) return false;
        return true;
    }
};

void excused_misses_are_played_and_counted_but_never_remove() {
    Rig rig;
    ScriptedHost host;
    const InsertChainRef r = rig.bind(host);
    rig.client.excuse(r.channel_slot, r.channel_generation, r.latency_generation);
    CHECK(rig.client.slot_status(r.channel_slot).excused);
    // The host paused to re-activate: three times the removal's streak.
    const uint32_t n = 3 * kMaxConsecutiveMisses;
    for (uint32_t i = 0; i < n; ++i) {
        CHECK(rig.step(r) == Outcome::Missed);
        // §3: the first miss fades the last sample out, then silence.
        if (i == 0) CHECK(rig.out[0] == 0.5f * 63.f / 64.f && rig.out[kFadeFrames - 1] == 0.f);
        else CHECK(rig.silent());
    }
    SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(!st.removed && !rig.client.removed(r.channel_slot));
    CHECK(st.misses == n && st.excused_misses == n);
    CHECK(st.streak == 0);
    CHECK(st.excused);
    // It resumes: collected again, ramped in; still excused until the plan.
    host.complete();
    CHECK(rig.step(r) == Outcome::Missed);  // completed late: discarded, never played late
    host.complete();
    CHECK(rig.step(r) == Outcome::Collected);
    CHECK(rig.out[0] == 0.f && rig.out[kBlock - 1] == 0.5f * float(kBlock - 1) / float(kBlock));
    st = rig.client.slot_status(r.channel_slot);
    CHECK(st.excused && st.streak == 0 && !st.removed);
}

void a_plan_from_a_newer_latency_generation_ends_the_excuse() {
    Rig rig;
    ScriptedHost host;
    const InsertChainRef r = rig.bind(host);
    rig.client.excuse(r.channel_slot, r.channel_generation, 5);
    // The same plan, a rebuild from the same generation, and one from an
    // older one: none was built from what Reconfigured carries.
    InsertChainRef same = r, older = r;
    same.latency_generation = 5;
    older.latency_generation = 4;
    for (const InsertChainRef& p : {r, same, older, same}) CHECK(rig.step(p) == Outcome::Missed);
    CHECK(rig.client.slot_status(r.channel_slot).excused);
    CHECK(rig.client.slot_status(r.channel_slot).streak == 0);
    // The plan built from Reconfigured's generation is swapped in: its first
    // callback ends the excuse, and that callback's miss already counts.
    InsertChainRef swapped = r;
    swapped.latency_generation = 6;
    Outcome o = rig.step(swapped);
    uint32_t callbacks = 1;
    SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(!st.excused);
    CHECK(o == Outcome::Missed && st.streak == 1);
    CHECK(st.excused_misses == 4 && st.misses == 5);
    while (o != Outcome::Removed && callbacks < 3 * kMaxConsecutiveMisses) {
        o = rig.step(swapped);
        ++callbacks;
    }
    CHECK(o == Outcome::Removed);
    CHECK(callbacks == kMaxConsecutiveMisses);
}

void a_generation_ahead_across_the_wrap_still_ends_it() {
    Rig rig;
    ScriptedHost host;
    InsertChainRef r = rig.bind(host);
    rig.client.excuse(r.channel_slot, r.channel_generation, 0xFFFFFFFFu);
    r.latency_generation = 0xFFFFFFFFu;
    rig.step(r);
    CHECK(rig.client.slot_status(r.channel_slot).excused);
    r.latency_generation = 0;
    rig.step(r);
    CHECK(!rig.client.slot_status(r.channel_slot).excused);
}

void an_excuse_for_another_host_is_ignored() {
    Rig rig;
    ScriptedHost host;
    const InsertChainRef r = rig.bind(host);
    rig.client.excuse(r.channel_slot, r.channel_generation + 2, r.latency_generation);
    rig.client.excuse(Rig::config().max_channels, r.channel_generation, r.latency_generation);
    rig.client.excuse(kNoSlot, r.channel_generation, r.latency_generation);
    CHECK(!rig.client.slot_status(r.channel_slot).excused);
    uint32_t callbacks = 0;
    Outcome o = Outcome::Collected;
    while (o != Outcome::Removed && callbacks < 3 * kMaxConsecutiveMisses) {
        o = rig.step(r);
        ++callbacks;
    }
    CHECK(o == Outcome::Removed && callbacks == kMaxConsecutiveMisses);
    CHECK(rig.client.slot_status(r.channel_slot).excused_misses == 0);
}

void the_kill_and_a_new_host_end_it() {
    Rig rig;
    ScriptedHost host;
    const InsertChainRef r = rig.bind(host);
    rig.client.excuse(r.channel_slot, r.channel_generation, r.latency_generation);
    for (uint32_t i = 0; i < 2 * kMaxConsecutiveMisses; ++i) rig.step(r);
    // The control thread's kill (a Reconfigured that never came): from here
    // the streak counts, and the slot is removed within 8 more misses.
    rig.client.end_excuse(r.channel_slot);
    CHECK(!rig.client.slot_status(r.channel_slot).excused);
    uint32_t callbacks = 0;
    Outcome o = Outcome::Missed;
    while (o != Outcome::Removed && callbacks < 3 * kMaxConsecutiveMisses) {
        o = rig.step(r);
        ++callbacks;
    }
    CHECK(o == Outcome::Removed && callbacks == kMaxConsecutiveMisses);
    rig.client.end_excuse(kNoSlot);  // out of range: nothing

    // assign() hands the slot to a new host with no excuse of the old one's.
    rig.client.excuse(r.channel_slot, r.channel_generation, r.latency_generation);
    CHECK(rig.client.slot_status(r.channel_slot).excused);
    rig.client.retire(r.channel_slot);
    const uint32_t slot = rig.client.acquire_slot();
    ScriptedHost next;
    rig.client.assign(slot, next.binding());
    for (uint32_t s = 0; s < Rig::config().max_channels; ++s) CHECK(!rig.client.slot_status(s).excused);
    CHECK(rig.client.slot_status(slot).excused_misses == 0);
}

#ifdef __linux__

uint64_t now_ms() {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

// ---- the scripted host
//
// deaf-reconfigure: takes Reconfigure and never answers it, beating on.
// reconfigure: answers it with Reconfigured, latency_generation 2, after the
// region's (host_control.h, "Ordering": region first).
int fake_host(const std::string& mode) {
    std::string err;
    auto ctl = platform::ControlChannel::adopt(3, err);
    struct stat st {};
    if (!ctl || ::fstat(4, &st) != 0) return 2;
    void* base = ::mmap(nullptr, std::size_t(st.st_size), PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0);
    if (base == MAP_FAILED) return 2;
    plugin::ChannelHeader& h = *static_cast<plugin::ChannelHeader*>(base);
    pc::Reassembler in(pc::kMaxMessageBytes);
    const auto add = [&](const std::string& datagram, std::string& message) {
        return in.add(datagram, message, err) == pc::Reassembler::Result::Complete;
    };
    const auto receive = [&](std::string& message) {
        std::string datagram;
        for (;;) {
            if (ctl->receive(datagram, pc::kMaxFrameBytes, nullptr, 5000, err) != platform::IoStatus::Ok) return false;
            if (add(datagram, message)) return true;
        }
    };
    const auto msg = [&](const auto& m) {
        std::string out;
        pc::encode(m, out);
        std::vector<std::string> frames;
        if (!pc::split_frames(out, frames, err)) return;
        for (const std::string& f : frames) ctl->send(f, 1000, err);
    };
    std::string m;
    pc::EngineHello ehello;
    pc::Load load;
    if (!receive(m) || !pc::decode(m, ehello, err) || !receive(m) || !pc::decode(m, load, err)) return 2;
    pc::Hello hello;
    hello.pid = uint64_t(::getpid());
    msg(hello);
    h.latency_frames.store(h.block_frames, std::memory_order_relaxed);
    h.latency_generation.store(1, std::memory_order_release);
    h.state.store(uint32_t(plugin::HostState::Ready), std::memory_order_release);
    pc::Loaded loaded;
    loaded.latency_frames = h.block_frames;
    loaded.latency_generation = 1;
    for (const pc::LoadInstance& li : load.instances) {
        pc::LoadedInstance i;
        for (uint32_t p = 0; p < li.params; ++p) i.params.push_back({"p" + std::to_string(p), 0.f, 1.f, 0.f});
        loaded.instances.push_back(std::move(i));
    }
    msg(loaded);
    while (h.shutdown.load(std::memory_order_acquire) == 0) {
        h.heartbeat.fetch_add(1, std::memory_order_relaxed);
        std::string datagram;
        const platform::IoStatus r = ctl->receive(datagram, pc::kMaxFrameBytes, nullptr, 2, err);
        if (r == platform::IoStatus::Closed) break;
        pc::Reconfigure rc;
        if (r != platform::IoStatus::Ok || !add(datagram, m) || !pc::decode(m, rc, err)) continue;
        if (mode != "reconfigure") continue;
        h.latency_frames.store(h.block_frames + 64, std::memory_order_relaxed);
        h.latency_generation.store(2, std::memory_order_release);
        msg(pc::Reconfigured{rc.request, 2, h.block_frames + 64});
    }
    return 0;
}

std::string self_path() {
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    return n > 0 ? std::string(buf, std::size_t(n)) : std::string();
}

ClientConfig host_client_config() {
    ClientConfig c;
    c.max_channels = 8;
    c.max_stores = 2;
    c.max_nodes = 2;
    c.store_slots = 1024;
    return c;
}

ChainSpec fake_spec() {
    ChainSpec s;
    s.plugins = {"urn:sonora:fake#one"};
    s.param_counts = {1};
    s.channels = 1;
    return s;
}

// poll() every 5 ms until the first host is bound: progress-bounded on the
// host's Ready, 5 s at most for a host that never gets there.
bool until_swapped(SupervisedChain& c) {
    const uint64_t end = now_ms() + 5000;
    while (now_ms() < end) {
        if (c.poll(now_ms()) == SupervisedChain::Event::Swapped) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

void stop(SupervisedChain& chain) {
    chain.request_stop(now_ms());
    const uint64_t end = now_ms() + 5000;
    bool stopped = false;
    while (!stopped && now_ms() < end) {
        stopped = chain.stopped(now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(stopped);
}

bool send_reconfigure(HostProcess& h, uint32_t request) {
    std::string bytes, error;
    pc::encode(pc::Reconfigure{request}, bytes);
    return h.send(bytes, error);
}

int scenario_timeout() {
    std::printf("timeout: no Reconfigured within %d ms kills the host and ends the excuse\n",
                pc::kReconfigureTimeoutMs);
    ::setenv("SONORA_FAKE_HOST", "deaf-reconfigure", 1);
    PluginClient client(host_client_config());
    SupervisorConfig scfg;
    scfg.host_path = self_path();
    scfg.sample_rate = 48000;
    scfg.block_frames = 128;
    HostSupervisor sup(scfg, client);
    if (!sup.ok()) return 1;
    SupervisedChain chain(sup, fake_spec(), 0, 0);
    std::string error;
    CHECK(chain.begin(error));
    CHECK(until_swapped(chain));
    HostProcess* h = chain.host();
    if (!h) return 1;
    const InsertChainRef ref = chain.node();
    CHECK(ref.latency_generation == 1);
    // The RtCommand, as the audio thread applies it, then the request.
    client.excuse(ref.channel_slot, ref.channel_generation, ref.latency_generation);
    CHECK(send_reconfigure(*h, 7));
    const uint64_t t0 = now_ms();
    CHECK(chain.poll(t0) == SupervisedChain::Event::None);
    CHECK(client.slot_status(ref.channel_slot).excused);
    CHECK(h->pump(t0 + uint64_t(pc::kReconfigureTimeoutMs) / 2));
    CHECK(client.slot_status(ref.channel_slot).excused);
    // Past the bound: hung, killed on the crash path, the excuse gone.
    const SupervisedChain::Event e = chain.poll(t0 + uint64_t(pc::kReconfigureTimeoutMs) + 1);
    CHECK(e == SupervisedChain::Event::Restarting);
    CHECK(h->protocol_fault().find("Reconfigured") != std::string::npos);
    CHECK(!client.slot_status(ref.channel_slot).excused);
    stop(chain);
    return 0;
}

// ADR-0088 (review B2 on #813): a host that never answers OpenEditor is hung
// past kReplyTimeoutMs, as one deaf to Reconfigure is past its own bound, so
// the editor it would leave Opening for ever is closed by the crash path.
int scenario_editor_timeout() {
    std::printf("editor_timeout: no answer to OpenEditor within %d ms kills the host\n", pc::kReplyTimeoutMs);
    ::setenv("SONORA_FAKE_HOST", "deaf-reconfigure", 1);  // deaf to OpenEditor too
    PluginClient client(host_client_config());
    SupervisorConfig scfg;
    scfg.host_path = self_path();
    scfg.sample_rate = 48000;
    scfg.block_frames = 128;
    HostSupervisor sup(scfg, client);
    if (!sup.ok()) return 1;
    SupervisedChain chain(sup, fake_spec(), 0, 0);
    std::string error;
    CHECK(chain.begin(error));
    CHECK(until_swapped(chain));
    HostProcess* h = chain.host();
    if (!h) return 1;
    std::string bytes;
    pc::encode(pc::OpenEditor{0x80000000u, 0, {}}, bytes);
    CHECK(h->send(bytes, error));
    const uint64_t t0 = now_ms();
    CHECK(chain.poll(t0) == SupervisedChain::Event::None);
    CHECK(h->pump(t0 + uint64_t(pc::kReplyTimeoutMs) / 2));
    const SupervisedChain::Event e = chain.poll(t0 + uint64_t(pc::kReplyTimeoutMs) + 1);
    CHECK(e == SupervisedChain::Event::Restarting);
    CHECK(h->protocol_fault().find("OpenEditor") != std::string::npos);
    stop(chain);
    return 0;
}

int scenario_answered() {
    std::printf("answered: a Reconfigured in time cancels the bound and moves latency_generation\n");
    ::setenv("SONORA_FAKE_HOST", "reconfigure", 1);
    PluginClient client(host_client_config());
    SupervisorConfig scfg;
    scfg.host_path = self_path();
    scfg.sample_rate = 48000;
    scfg.block_frames = 128;
    HostSupervisor sup(scfg, client);
    if (!sup.ok()) return 1;
    SupervisedChain chain(sup, fake_spec(), 0, 0);
    std::string error;
    CHECK(chain.begin(error));
    CHECK(until_swapped(chain));
    HostProcess* h = chain.host();
    if (!h) return 1;
    const InsertChainRef ref = chain.node();
    client.excuse(ref.channel_slot, ref.channel_generation, ref.latency_generation);
    CHECK(send_reconfigure(*h, 9));
    // Progress-bounded: until the reply is taken, 5 s at most.
    bool answered = false;
    const uint64_t end = now_ms() + 5000;
    while (!answered && now_ms() < end) {
        chain.poll(now_ms());
        for (const std::string& m : chain.take_host_messages()) {
            pc::Type t{};
            answered = answered || (pc::peek_type(m, t) && t == pc::Type::Reconfigured);
        }
        if (!answered) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(answered);
    CHECK(chain.refresh_latency());
    const InsertChainRef next = chain.node();
    CHECK(next.latency_generation == 2 && chain.latency_frames() == 128 + 64);
    // Answered: no deadline left to pass.
    CHECK(h->pump(now_ms() + 2 * uint64_t(pc::kReconfigureTimeoutMs)));
    // The message did not end the excuse; the plan built from it will.
    CHECK(client.slot_status(ref.channel_slot).excused);
    stop(chain);
    return 0;
}

#endif  // __linux__

}  // namespace

int main(int argc, char** argv) {
#ifdef __linux__
    if (const char* mode = std::getenv("SONORA_FAKE_HOST")) {
        for (int i = 1; i < argc; ++i) {
            const std::string k = argv[i];
            if (k == "--version") {
                char line[128];
                pc::format_host_version_line(line, sizeof line);
                std::printf("%s\n", line);
                return 0;
            }
            if (k == "--control-fd") return fake_host(mode);
        }
    }
#endif
    const std::string scenario = argc > 1 ? argv[1] : "";
    int r = 0;
    if (scenario.empty()) {
        excused_misses_are_played_and_counted_but_never_remove();
        a_plan_from_a_newer_latency_generation_ends_the_excuse();
        a_generation_ahead_across_the_wrap_still_ends_it();
        an_excuse_for_another_host_is_ignored();
        the_kill_and_a_new_host_end_it();
#ifdef __linux__
    } else if (scenario == "timeout") {
        r = scenario_timeout();
    } else if (scenario == "answered") {
        r = scenario_answered();
    } else if (scenario == "editor_timeout") {
        r = scenario_editor_timeout();
#endif
    } else {
        std::fprintf(stderr, "unknown scenario %s\n", scenario.c_str());
        r = 2;
    }
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    else std::printf("plugin_client excused%s%s: ok\n", scenario.empty() ? "" : " ", scenario.c_str());
    return failures ? 1 : r;
}

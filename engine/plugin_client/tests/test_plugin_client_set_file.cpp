// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0345: a file slot set through the supervisor (host wire 7). Before
// it, SetFile was sent as a message nobody answers and a FileSet from the
// host was a fault ("a message type no host sends").
//
//   answered     SetFile is a request: the FileSet that answers it is held
//                and taken by the owner, ok or with the plug-in's reason,
//                and the host stays up
//   unsolicited  a FileSet answering no SetFile is a protocol fault
//   overdue      a SetFile without its FileSet past kReplyTimeoutMs of the
//                first pump is a fault (the pump's clock is the test's, not
//                the wall's)
//
// The test binary is its own scripted host (SONORA_FAKE_HOST), as
// test_plugin_client_host_watch is: no plugin, no sonora-plugin-host.
#include "sonora/platform/ipc.h"
#include "sonora/platform/process.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin/set_file.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_client/plugin_client.h"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace sonora;
using namespace sonora::plugin_client;
namespace pc = sonora::plugin::control;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

uint64_t now_ms() {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

bool ends_with(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// ---- the scripted host
//
// file-answer: a SetFile whose path ends ".json" (or is empty) is loaded,
//              any other is refused with "not a target curve".
// file-unsolicited: one FileSet (request 7) in place of the answer to the
//              first message after Loaded, so it arrives once the chain is
//              bound: sent right after Loaded it raced the bind.
// file-silent: reads every message and answers none.
int fake_host(const std::string& mode) {
    std::string err;
    auto ctl = platform::ControlChannel::adopt(3, err);
    struct stat st {};
    if (!ctl || ::fstat(4, &st) != 0) return 2;
    void* base = ::mmap(nullptr, std::size_t(st.st_size), PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0);
    if (base == MAP_FAILED) return 2;
    plugin::ChannelHeader& h = *static_cast<plugin::ChannelHeader*>(base);
    pc::Reassembler in(pc::kMaxMessageBytes);
    bool closed = false;
    const auto receive = [&](std::string& message, int timeout_ms) {
        std::string datagram;
        for (;;) {
            const platform::IoStatus r = ctl->receive(datagram, pc::kMaxFrameBytes, nullptr, timeout_ms, err);
            closed = r == platform::IoStatus::Closed;
            if (r != platform::IoStatus::Ok) return false;
            switch (in.add(datagram, message, err)) {
                case pc::Reassembler::Result::Complete: return true;
                case pc::Reassembler::Result::Error: return false;
                case pc::Reassembler::Result::Partial: break;
            }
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
    if (!receive(m, 5000) || !pc::decode(m, ehello, err) || !receive(m, 5000) || !pc::decode(m, load, err)) return 2;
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
        if (!receive(m, 2)) {
            if (closed) break;
            continue;
        }
        if (mode == "file-unsolicited") {
            msg(pc::FileSet{7, 0, true, {}});
            continue;
        }
        pc::SetFile set;
        if (mode != "file-answer" || !pc::decode(m, set, err)) continue;
        const bool fits = set.path.empty() || ends_with(set.path, ".json");
        msg(pc::FileSet{set.request, set.instance, fits, fits ? std::string() : "not a target curve"});
    }
    return 0;
}

// ---- the engine side

std::string self_path() {
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    return n > 0 ? std::string(buf, std::size_t(n)) : std::string();
}

struct Rig {
    PluginClient client;
    SupervisorConfig scfg;
    std::unique_ptr<HostSupervisor> sup;
    Rig() : client(client_config()) {
        scfg.host_path = self_path();
        scfg.sample_rate = 48000;
        scfg.block_frames = 128;
        scfg.ready_timeout_ms = 10000;
        sup = std::make_unique<HostSupervisor>(scfg, client);
    }
    static ClientConfig client_config() {
        ClientConfig c;
        c.max_channels = 16;
        c.max_stores = 4;
        c.max_nodes = 4;
        c.store_slots = 1024;
        return c;
    }
};

ChainSpec fake_spec() {
    ChainSpec s;
    s.plugins = {"urn:sonora:fake#trim"};
    s.param_counts = {2};
    s.channels = 1;
    return s;
}

// Progress-bounded: polls until the host is bound, at most 1000 turns.
bool until_swapped(SupervisedChain& c) {
    for (int turn = 0; turn < 1000; ++turn) {
        if (c.poll(now_ms()) == SupervisedChain::Event::Swapped) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

// The FileSet answering `request`, pumping and taking until it arrives or
// the host faults; at most 1000 turns.
bool take_file_set(SupervisedChain& chain, HostProcess& h, uint32_t request, pc::FileSet& out) {
    for (int turn = 0; turn < 1000; ++turn) {
        if (!h.pump(now_ms())) return false;
        for (const std::string& m : chain.take_host_messages()) {
            pc::Type t{};
            std::string e;
            if (pc::peek_type(m, t) && t == pc::Type::FileSet && pc::decode(m, out, e) && out.request == request)
                return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

void stop(SupervisedChain& chain) {
    chain.request_stop(now_ms());
    bool stopped = false;
    for (int turn = 0; turn < 1000 && !stopped; ++turn) {
        stopped = chain.stopped(now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(stopped, "stopped once asked");
}

int scenario_answered() {
    std::printf("answered: SetFile is a request, its FileSet is held for the owner\n");
    ::setenv("SONORA_FAKE_HOST", "file-answer", 1);
    Rig rig;
    if (!rig.sup->ok()) return 1;
    SupervisedChain chain(*rig.sup, fake_spec(), 0, 0);
    std::string error;
    check(chain.begin(error), "spawned");
    check(until_swapped(chain), "Ready and bound");
    HostProcess* h = chain.host();
    if (!h) return 1;
    (void)chain.take_host_messages();

    std::string bytes;
    pc::encode(pc::SetFile{1, 0, "target", "/tmp/warm.json"}, bytes);
    check(h->send(bytes, error), "SetFile queued");
    check(!h->send(bytes, error), "the same request id again is refused while outstanding");
    pc::FileSet got;
    check(take_file_set(chain, *h, 1, got) && got.ok && got.instance == 0, "its FileSet: ok, for instance 0");
    check(h->protocol_fault().empty(), "no fault: the host answered what it was asked");

    pc::encode(pc::SetFile{2, 0, "target", "/tmp/song.wav"}, bytes);
    check(h->send(bytes, error), "a second SetFile queued");
    check(take_file_set(chain, *h, 2, got) && !got.ok && got.text == "not a target curve",
          "a refused load: not ok, with the plug-in's reason");
    check(h->protocol_fault().empty(), "a refusal is an answer, not a fault");
    stop(chain);
    return 0;
}

int scenario_unsolicited() {
    std::printf("unsolicited: a FileSet answering no SetFile is a fault\n");
    ::setenv("SONORA_FAKE_HOST", "file-unsolicited", 1);
    Rig rig;
    if (!rig.sup->ok()) return 1;
    SupervisedChain chain(*rig.sup, fake_spec(), 0, 0);
    std::string error;
    check(chain.begin(error), "spawned");
    check(until_swapped(chain), "Ready and bound");
    HostProcess* h = chain.host();
    if (!h) return 1;
    std::string bytes;
    pc::encode(pc::SetFile{1, 0, "target", "/tmp/warm.json"}, bytes);
    check(h->send(bytes, error), "SetFile 1 queued; the host answers with a FileSet for request 7");
    bool faulted = false;
    for (int turn = 0; turn < 1000 && !faulted; ++turn) {
        faulted = !h->pump(now_ms());
        (void)chain.take_host_messages();
        if (!faulted) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(faulted && h->protocol_fault().find("answering no SetFile") != std::string::npos,
          "the pump faults, naming a FileSet that answers no SetFile");
    std::printf("  fault: %s\n", h->protocol_fault().c_str());
    stop(chain);
    return 0;
}

int scenario_overdue() {
    std::printf("overdue: a SetFile unanswered past kReplyTimeoutMs is a fault\n");
    ::setenv("SONORA_FAKE_HOST", "file-silent", 1);
    Rig rig;
    if (!rig.sup->ok()) return 1;
    SupervisedChain chain(*rig.sup, fake_spec(), 0, 0);
    std::string error;
    check(chain.begin(error), "spawned");
    check(until_swapped(chain), "Ready and bound");
    HostProcess* h = chain.host();
    if (!h) return 1;
    std::string bytes;
    pc::encode(pc::SetFile{1, 0, "target", "/tmp/warm.json"}, bytes);
    check(h->send(bytes, error), "SetFile queued");
    const uint64_t t0 = now_ms();
    check(h->pump(t0), "the first pump starts the bound");
    check(h->pump(t0 + pc::kReplyTimeoutMs), "at the bound: not yet overdue");
    check(!h->pump(t0 + pc::kReplyTimeoutMs + 1) &&
              h->protocol_fault().find("no answer to SetFile") != std::string::npos,
          "past it: a fault naming the unanswered SetFile");
    std::printf("  fault: %s\n", h->protocol_fault().c_str());
    stop(chain);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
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
    const std::string scenario = argc > 1 ? argv[1] : "";
    int r = 2;
    if (scenario == "answered") r = scenario_answered();
    else if (scenario == "unsolicited") r = scenario_unsolicited();
    else if (scenario == "overdue") r = scenario_overdue();
    else std::fprintf(stderr, "unknown scenario %s\n", scenario.c_str());
    if (failures) std::printf("%d check(s) failed\n", failures);
    return failures ? 1 : r;
}

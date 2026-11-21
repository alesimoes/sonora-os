// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-plugin-host in render mode (ADR-0305, contracts/plugin
// render_mode.h), driven the way the offline bounce will drive it: its own
// futex clock, SetRenderMode between EngineHello and Load, and a loop that
// waits for every block. One case per run:
//
//   test_render_mode_host --host EXE --lv2 BUNDLE [--vst3 BUNDLE] CASE
//
// Exit 0 pass, 1 fail, 77 a bundle the case needs is not there (said on
// stdout; a failure in ctest unless SONORA_PLUGIN_TESTS_ALLOW_SKIP is ON).

#include "render_host_harness.h"

#include <cstdlib>
#include <functional>
#include <map>
#include <sys/stat.h>

using namespace sonora;
using namespace sonora::render_test;

namespace {

constexpr int kSkip = 77;
const char* const kSleep = "urn:sonora:test#sleep";
const char* const kWorker = "urn:sonora:test#worker";
const char* const kVst3Offline = "vst3:534F4E4F52415653543354455354000C";
const char* const kVst3NoOffline = "vst3:534F4E4F52415653543354455354000D";
// The worker plugin's work() never returns at this gain (tests/lv2).
constexpr float kHangGain = 0.25f;
constexpr uint64_t kSecond = 1'000'000'000ull;
// The bounce's per-block limit is 10 s (ADR-0305 §7); a block that should
// finish gets that here too, so only a hang can reach it.
constexpr uint64_t kBlockLimitNs = 10 * kSecond;

std::string g_host, g_lv2, g_vst3;
int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

bool exists(const std::string& p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0;
}

std::vector<std::string> bundles() {
    std::vector<std::string> b{g_lv2};
    if (!g_vst3.empty()) b.push_back(g_vst3);
    return b;
}

void ramp(uint64_t block, float* in) {
    for (uint32_t i = 0; i < kBlock; ++i) in[i] = float((block * kBlock + i) % 97) / 97.f - 0.5f;
}

// Every sample of `out` is `gain` times `in`, exactly (a power of two).
bool scaled(const float* in, const float* out, float gain) {
    for (uint32_t i = 0; i < kBlock; ++i)
        if (out[i] != gain * in[i]) return false;
    return true;
}

bool ready(RenderHost& host, const Start& s) {
    if (!host.start(s) || host.wait_ready(30 * kSecond) != plugin::HostState::Ready) {
        std::printf("  the host did not come up Ready\n");
        return false;
    }
    std::string m;
    return host.expect(pc::Type::Hello, m, 10000) && host.expect(pc::Type::Loaded, m, 10000);
}

// The host refused the engine: its exit code, and the text of the Fault it
// sent first (empty when none came).
int refused(const Start& s, std::string& fault_text) {
    RenderHost host(g_host, bundles());
    if (!host.start(s)) return -1;
    const int code = host.wait_exit(30 * kSecond);
    std::string m, e;
    pc::Fault f;
    if (host.expect(pc::Type::Fault, m, 0) && pc::decode(m, f, e)) fault_text = f.text;
    return code;
}

int case_handshake() {
    RenderHost host(g_host, bundles());
    if (!ready(host, {{{kSleep}}})) return 1;
    check((host.h->host_flags.load() & plugin::kHostRealtime) == 0, "a render host is not at SCHED_FIFO");
    bool all = true;
    for (uint64_t b = 0; b < 16; ++b) {
        float in[kBlock], out[kBlock];
        ramp(b, in);
        all = all && host.render(in, out, kBlockLimitNs) == Outcome::Done && scaled(in, out, 1.f);
    }
    check(all, "SetRenderMode before Load is accepted, and 16 blocks come back as submitted");
    return 0;
}

int case_second() {
    Start s{{{kSleep}}};
    s.render_before_load = 2;
    std::string text;
    check(refused(s, text) == plugin::kHostExitUsage, "a second SetRenderMode: exit 2");
    check(text.find("a second SetRenderMode") != std::string::npos, "and the Fault says so");
    return 0;
}

int case_after_load() {
    Start s{{{kSleep}}};
    s.render_before_load = 0;
    s.render_after_load = true;
    std::string text;
    check(refused(s, text) == plugin::kHostExitUsage, "SetRenderMode after Load: exit 2");
    check(text.find("SetRenderMode after Load") != std::string::npos, "and the Fault names it");
    return 0;
}

int case_timer_clock() {
    Start s{{{kSleep}}};
    s.clock = plugin::WakeMode::Timer;
    std::string text;
    check(refused(s, text) == plugin::kHostExitUsage, "render mode on a timer-paced clock: exit 2");
    check(text.find("futex") != std::string::npos, "and the Fault says it needs its own futex clock");
    return 0;
}

// An engine still on wire 5 (it cannot send SetRenderMode): this host
// refuses its hello before writing anything, so nothing can render live by
// mistake.
int case_old_wire() {
    RenderHost host(g_host, bundles());
    Start s{{{kSleep}}};
    s.wire = 5;
    s.render_before_load = 0;
    if (!host.start(s)) return 1;
    check(host.wait_exit(30 * kSecond) == plugin::kHostExitIncompatible, "a wire 5 EngineHello: exit 3");
    check(host.inbox_size() == 0, "having sent nothing, not even Hello");
    return 0;
}

// Three periods of sleep per block: live, every block would miss; here each
// is waited for and none is lost.
int case_slow() {
    RenderHost host(g_host, bundles());
    const float sleep_ms = 3.f * 1000.f * float(kBlock) / float(kRate);
    if (!ready(host, {{{kSleep, 1, sleep_ms}}})) return 1;
    bool all = true;
    for (uint64_t b = 0; b < 40 && all; ++b) {
        float in[kBlock], out[kBlock];
        ramp(b, in);
        all = host.render(in, out, kBlockLimitNs) == Outcome::Done && scaled(in, out, 1.f);
    }
    check(all, "a plug-in three periods slow per block: 40 blocks, every one complete and intact");
    return 0;
}

// The worker's reply lands within the run that asked: a change at block N is
// heard from block N + 1, on every run, whatever work() costs (2 ms here).
int case_worker() {
    RenderHost host(g_host, bundles());
    if (!ready(host, {{{kWorker, 1, 1.f}}})) return 1;
    float in[kBlock], out[kBlock];
    std::fill(in, in + kBlock, 1.f);
    bool warm = true;
    for (int b = 0; b < 4; ++b) warm = warm && host.render(in, out, kBlockLimitNs) == Outcome::Done && out[0] == 1.f;
    check(warm, "gain 1 before any change");
    for (float g : {0.5f, 0.75f}) {
        const float before = out[0];
        host.change(0, 0, g);
        const bool asked = host.render(in, out, kBlockLimitNs) == Outcome::Done && out[0] == before;
        const bool heard = host.render(in, out, kBlockLimitNs) == Outcome::Done && scaled(in, out, g);
        check(asked && heard, g == 0.5f ? "gain 0.5 applies exactly one block after it was set"
                                         : "and 0.75 the same, every time");
    }
    return 0;
}

// A plug-in that never returns: the host does not give up on its own; the
// waiting side's limit ends it and the region names the instance.
int case_hang() {
    RenderHost host(g_host, bundles());
    if (!ready(host, {{{kSleep}, {kWorker, 1, 1.f}}})) return 1;
    float in[kBlock], out[kBlock];
    ramp(0, in);
    check(host.render(in, out, kBlockLimitNs) == Outcome::Done, "a block before the hang completes");
    host.change(1, 0, kHangGain);
    // The test's own limit, standing for the bounce's 10 s: only a hang
    // reaches it, so it is a bound, not a timing.
    check(host.render(in, out, kSecond) == Outcome::TimedOut, "the hung block is not completed");
    check(plugin::checked_instance(host.h->current_instance.load(), 2) == 1,
          "current_instance names instance 1, the hung plug-in");
    check(host.alive() && plugin::checked_state(host.h->state.load()) == plugin::HostState::Ready,
          "the host neither exits nor faults on its own: the engine's limit decides");
    host.kill_now();
    return 0;
}

// The offline class plays at gain 1 only when set up and run with kOffline.
int case_vst3(const char* id, bool render, float want, const char* what) {
    RenderHost host(g_host, bundles());
    Start s{{{id}}};
    s.render_before_load = render ? 1 : 0;
    if (!ready(host, s)) return 1;
    float in[kBlock], out[kBlock];
    ramp(3, in);
    check(host.render(in, out, kBlockLimitNs) == Outcome::Done && scaled(in, out, want), what);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string which;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--host" && i + 1 < argc) g_host = argv[++i];
        else if (a == "--lv2" && i + 1 < argc) g_lv2 = argv[++i];
        else if (a == "--vst3" && i + 1 < argc) g_vst3 = argv[++i];
        else which = a;
    }
    const bool vst3 = which.rfind("vst3", 0) == 0;
    if (!exists(g_host) || !exists(g_lv2) || (vst3 && !exists(g_vst3))) {
        std::printf("SKIP: %s: the host or a test bundle is not built (--host, --lv2%s)\n", which.c_str(),
                    vst3 ? ", --vst3" : "");
        return kSkip;
    }
    // The host kills itself when its parent goes; a SIGPIPE on a socket the
    // host closed must not end the test first.
    signal(SIGPIPE, SIG_IGN);
    const std::map<std::string, std::function<int()>> cases = {
        {"handshake", case_handshake},
        {"second", case_second},
        {"after_load", case_after_load},
        {"timer_clock", case_timer_clock},
        {"old_wire", case_old_wire},
        {"slow", case_slow},
        {"worker", case_worker},
        {"hang", case_hang},
        {"vst3_offline", [] { return case_vst3(kVst3Offline, true, 1.f, "VST3 in render mode runs kOffline"); }},
        {"vst3_live", [] { return case_vst3(kVst3Offline, false, 0.5f, "and live, still kRealtime"); }},
        {"vst3_fallback",
         [] { return case_vst3(kVst3NoOffline, true, 1.f, "a VST3 refusing kOffline renders in kRealtime"); }},
    };
    const auto it = cases.find(which);
    if (it == cases.end()) {
        std::printf("usage: %s --host EXE --lv2 BUNDLE [--vst3 BUNDLE] CASE\n", argv[0]);
        return 2;
    }
    std::printf("render mode: %s\n", which.c_str());
    const int rc = it->second();
    return rc != 0 ? rc : failures ? 1 : 0;
}

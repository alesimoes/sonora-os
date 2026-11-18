// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginEditors over PluginHosting against real sonora-plugin-host processes
// (ADR-0088, follow-ups of plugins.host.editors, #813). The rig is the
// control server's loop in miniature, as in test_plugin_hosting.cpp, with the
// editor service beside the hosting; the editor events are what a client sees.
//
//   lv2_failed     an LV2 insert has no hosted UI: Opening, then Failed with
//                  the host's reason, and an open again is tried again
//   deaf_host      a host that is stopped never answers OpenEditor: the
//                  supervisor's own deadline faults it and the editor is
//                  Closed with "no answer to OpenEditor" (the real timeout
//                  path, with the clock moved past kReplyTimeoutMs, never a
//                  wait for it)
//   open_raise_close  (needs a display and the in-tree VST3 editor class)
//                  open: Opening then Open; a second open raises and changes
//                  nothing; close: Closed with no reason
//   swap_closes    (same) a session opened closes the editor, with a reason
//   host_crash     (same) a host killed under an open editor: Closed with
//                  the reason its host stopped
//
// Waits are bounded by turns of the loop, not by the clock. Exit 77: a
// plug-in or a display this needs is missing.
#include <sys/stat.h>
#include <unistd.h>

#include <signal.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/plugin_editor.h"
#include "sonora/fake_backend.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin_editors.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"
#include "sonora/session.h"

using namespace sonora;
using namespace sonora::model;

namespace {

namespace pc = plugin::control;

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr int kSkip = 77;
constexpr uint32_t kBlock = 128;
constexpr int kTurnLimit = 20000;
const std::string kDir = "test_plugin_editors_hosting_session";
const std::string kScratch = "test_plugin_editors_hosting_scratch";
const char* const kEgAmp = "http://lv2plug.in/plugins/eg-amp";
// The in-tree VST3 class with an X11 editor (sonora_test_vst3.cpp, Kind::Editor).
const char* const kVst3Editor = "534F4E4F52415653543354455354000B";

uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}
uint64_t now_ms() { return now_ns() / 1'000'000; }

struct Args {
    std::string host, scenario;
    std::vector<std::string> bundles;
};

AddTrack track_op(Id track, Id playlist, const std::string& name) {
    AddTrack op;
    op.track = track;
    op.playlist = playlist;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(0);
    op.mix.pan = -1.0f;
    return op;
}

AddInsert insert_op(Id track, Id insert, uint8_t slot, PluginFormat format, const char* id) {
    AddInsert op;
    op.track = track;
    op.insert = insert;
    op.slot = slot;
    op.plugin = PluginRef{format, id, id, "test"};
    return op;
}

struct Rig {
    std::unique_ptr<Session> session;
    std::unique_ptr<PlaybackController> ctl;
    std::unique_ptr<PluginScanner> scanner;
    std::unique_ptr<PluginHosting> hosting;
    // After the hosting: it is destroyed first and clears its link.
    std::unique_ptr<PluginEditors> editors;
    History history;
    std::vector<float> out[2];
    float* outs[2];
    // Every PluginEditor event so far, in order, as a client would get them.
    std::vector<api::PluginEditorState> seen;

    explicit Rig(const Args& a) : history(new_session(SessionSettings{})) {
        std::filesystem::remove_all(kDir);
        SessionConfig cfg;
        cfg.dir = kDir;
        cfg.track_count = 2;
        cfg.ring_seconds = 0.1;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 128;
        cfg.playback.max_block_frames = 256;
        cfg.playback.max_segments = 64;
        cfg.playback.max_param_stores = 16;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        for (int o = 0; o < 2; ++o) {
            out[o].assign(kBlock, 0.f);
            outs[o] = out[o].data();
        }
        ctl = std::make_unique<PlaybackController>(*session);
        PluginHostingConfig hc;
        hc.host_path = a.host;
        hc.bundles = a.bundles;
        hc.block_frames = kBlock;
        hc.max_block_frames = 256;
        hc.max_stores = 16;
        hc.ready_timeout_ms = 10000;
        hc.plugin_scratch_root = std::filesystem::absolute(kScratch).string();
        PluginScannerConfig sc;
        sc.host_path = a.host;
        sc.bundles = a.bundles;
        sc.scan_at_start = false;
        scanner = std::make_unique<PluginScanner>(sc);
        hosting = std::make_unique<PluginHosting>(*session, hc, *scanner);
        editors = std::make_unique<PluginEditors>(*hosting);
        ctl->set_chain_resolver([this](const TrackEdit& t, uint32_t e, ChainBinding& b) { hosting->resolve(t, e, b); });
    }
    ~Rig() {
        editors.reset();
        hosting.reset();
        scanner.reset();
        ctl.reset();
        session.reset();
        std::filesystem::remove_all(kDir);
        std::filesystem::remove_all(kScratch);
    }

    bool apply(const model::Operation& op) {
        std::string e;
        const bool ok = history.apply(op, e);
        if (!ok) std::printf("  apply refused: %s\n", e.c_str());
        return ok;
    }
    void show(bool opened = false) {
        hosting->show(history.current(), opened);
        replan();
    }
    void replan() {
        std::string e;
        if (ctl->show(history.current(), e)) hosting->built(ctl->last_built_epoch());
        else std::printf("  plan refused: %s\n", e.c_str());
    }
    void collect() {
        for (const api::EngineEvent& e : editors->take_events()) {
            api::PluginEditorState s;
            std::string why;
            if (api::from_event(e, s, why)) seen.push_back(s);
            else std::printf("  undecodable editor event: %s\n", why.c_str());
        }
    }
    // One turn at the host clock `at`: a callback, the hosts, the plan.
    void turn_at(uint64_t at) {
        backend::AudioBlock b{};
        b.outputs = outs;
        b.output_count = 2;
        b.nframes = kBlock;
        b.callback_ns = now_ns();
        session->process(b);
        if (!session->reader().running()) session->reader().run_pass();
        scanner->exchange(false);
        PluginHosting::PollResult r = hosting->poll(at, history.current(), ctl->oldest_live_epoch());
        for (model::Operation& op : r.ops) apply(op);
        if (r.replan || !r.ops.empty()) {
            hosting->show(history.current(), false);
            replan();
        }
        ctl->pump();
        collect();
        std::this_thread::sleep_for(std::chrono::microseconds(2667));
    }
    void turn() { turn_at(now_ms()); }
    bool until(const std::function<bool()>& pred) {
        for (int i = 0; i < kTurnLimit; ++i) {
            if (pred()) return true;
            turn();
        }
        return pred();
    }
    bool running(Id insert) { return (hosting->insert_flags(insert) & api::kInsertRunning) != 0; }
    bool last_is(api::PluginEditorStatus s) const { return !seen.empty() && seen.back().state == s; }
    bool open(const char* slot, std::string& why) { return editors->open(0, slot, why); }
};

bool lv2_installed() {
    struct stat st {};
    return ::stat("/usr/lib/lv2/eg-amp.lv2", &st) == 0;
}

// The test process's children: the plug-in hosts it forked.
std::vector<pid_t> child_pids() {
    std::vector<pid_t> out;
    std::ifstream f("/proc/self/task/" + std::to_string(::getpid()) + "/children");
    pid_t p;
    while (f >> p) out.push_back(p);
    return out;
}

int scenario_lv2_failed(const Args& a) {
    std::printf("lv2_failed: an LV2 insert's editor\n");
    Rig rig(a);
    rig.apply(track_op(100, 101, "A"));
    rig.apply(insert_op(100, 500, 0, PluginFormat::Lv2, kEgAmp));
    rig.show(true);
    check(rig.until([&] { return rig.running(500); }), "the host is Ready");
    std::string why;
    check(rig.open("0", why), "the open is accepted");
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Failed); }), "Failed once the host answers");
    check(rig.seen.size() == 2 && rig.seen[0].state == api::PluginEditorStatus::Opening,
          "after Opening, nothing between");
    check(!rig.seen.empty() && !rig.seen.back().reason.empty(), "with the host's reason");
    if (!rig.seen.empty()) {
        std::printf("  reason: %s\n", rig.seen.back().reason.c_str());
        check(rig.seen.back().insert == 500 && rig.seen.back().at.track == 0 && rig.seen.back().at.slot == 0,
              "naming the insert and its address");
    }
    check(rig.running(500) && rig.hosting->faults().empty(), "the chain plays on, no fault");
    const size_t before = rig.seen.size();
    check(rig.open("0", why), "a Failed editor is tried again");
    check(rig.until([&] { return rig.seen.size() == before + 2 && rig.last_is(api::PluginEditorStatus::Failed); }),
          "and fails again, Opening then Failed");
    return failures ? 1 : 0;
}

int scenario_deaf_host(const Args& a) {
    std::printf("deaf_host: a host that never answers OpenEditor\n");
    Rig rig(a);
    rig.apply(track_op(100, 101, "A"));
    rig.apply(insert_op(100, 500, 0, PluginFormat::Lv2, kEgAmp));
    rig.show(true);
    check(rig.until([&] { return rig.running(500); }), "the host is Ready");
    const std::vector<pid_t> hosts = child_pids();
    check(hosts.size() == 1, "one host process");
    if (hosts.size() != 1) return 1;
    // Stopped before the request: it can never answer it.
    ::kill(hosts[0], SIGSTOP);
    std::string why;
    check(rig.open("0", why), "the open is accepted");
    rig.collect();
    check(rig.last_is(api::PluginEditorStatus::Opening), "Opening, no answer");
    // The deadline runs from the first poll after the send; the next poll is
    // past it. No reply is waited for.
    const uint64_t at = now_ms();
    rig.turn_at(at);
    rig.turn_at(at + uint64_t(pc::kReplyTimeoutMs) + 1);
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Closed); }),
          "the editor is Closed once the host is gone");
    const std::string reason = rig.seen.empty() ? "" : rig.seen.back().reason;
    std::printf("  reason: %s\n", reason.c_str());
    check(reason.find("no answer to OpenEditor") != std::string::npos,
          "and the reason is the supervisor's: no answer to OpenEditor");
    ::kill(hosts[0], SIGCONT);
    return failures ? 1 : 0;
}

// ---- with a display: the VST3 editor class, on the Xvfb ctest starts

bool editor_rig_ready(Rig& rig) {
    rig.apply(track_op(100, 101, "A"));
    rig.apply(insert_op(100, 500, 0, PluginFormat::Vst3, kVst3Editor));
    rig.show(true);
    return rig.until([&] { return rig.running(500); });
}

int scenario_open_raise_close(const Args& a) {
    std::printf("open_raise_close: the VST3 editor class\n");
    Rig rig(a);
    check(editor_rig_ready(rig), "the host is Ready");
    std::string why;
    check(rig.open("0", why), "open");
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Open); }), "Opening, then Open");
    check(rig.seen.size() == 2 && rig.seen[0].state == api::PluginEditorStatus::Opening, "no state between");
    check(rig.open("0", why), "a second open");
    check(rig.editors->service().raises() == 1, "is a raise");
    // The raise's answer changes nothing: let the host reply.
    for (int i = 0; i < 200; ++i) rig.turn();
    check(rig.seen.size() == 2 && rig.last_is(api::PluginEditorStatus::Open), "and the editor stays Open, no event");
    check(rig.editors->close(0, "0", why), "close");
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Closed); }), "Closed");
    check(rig.seen.back().reason.empty(), "with no reason: the operator asked");
    check(rig.editors->standing().empty(), "nothing stands");
    return failures ? 1 : 0;
}

int scenario_swap_closes(const Args& a) {
    std::printf("swap_closes: a session opened under an open editor\n");
    Rig rig(a);
    check(editor_rig_ready(rig), "the host is Ready");
    std::string why;
    check(rig.open("0", why), "open");
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Open); }), "Open");
    rig.show(true);
    rig.collect();
    check(rig.last_is(api::PluginEditorStatus::Closed), "Closed at once, before any chain of the new session");
    check(!rig.seen.back().reason.empty(), "with the engine's reason");
    std::printf("  reason: %s\n", rig.seen.back().reason.c_str());
    check(rig.editors->standing().empty(), "nothing stands for a client that attaches now");
    return failures ? 1 : 0;
}

int scenario_host_crash(const Args& a) {
    std::printf("host_crash: the host dies under an open editor\n");
    Rig rig(a);
    check(editor_rig_ready(rig), "the host is Ready");
    std::string why;
    check(rig.open("0", why), "open");
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Open); }), "Open");
    check(rig.hosting->kill_host_for_test(100), "the host is killed");
    check(rig.until([&] { return rig.last_is(api::PluginEditorStatus::Closed); }), "Closed");
    std::printf("  reason: %s\n", rig.seen.back().reason.c_str());
    check(rig.seen.back().reason.find("its plug-in host stopped") != std::string::npos, "naming that its host stopped");
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    Args a;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i];
        if (k == "--host") a.host = argv[i + 1];
        else if (k == "--scenario") a.scenario = argv[i + 1];
        else if (k == "--bundle") a.bundles.push_back(argv[i + 1]);
    }
    if (a.host.empty() || a.scenario.empty()) {
        std::fprintf(stderr, "usage: %s --host PATH --scenario NAME [--bundle PATH]...\n", argv[0]);
        return 2;
    }
    if (!lv2_installed()) {
        std::printf("SKIP: eg-amp is not installed (tools/Dockerfile.plugins)\n");
        return kSkip;
    }
    int rc = 2;
    if (a.scenario == "lv2_failed") rc = scenario_lv2_failed(a);
    else if (a.scenario == "deaf_host") rc = scenario_deaf_host(a);
    else if (a.scenario == "open_raise_close") rc = scenario_open_raise_close(a);
    else if (a.scenario == "swap_closes") rc = scenario_swap_closes(a);
    else if (a.scenario == "host_crash") rc = scenario_host_crash(a);
    else std::fprintf(stderr, "unknown scenario %s\n", a.scenario.c_str());
    if (rc == 0 && failures) rc = 1;
    std::printf("%s: %s\n", a.scenario.c_str(), rc == 0 ? "ok" : "FAILED");
    return rc;
}

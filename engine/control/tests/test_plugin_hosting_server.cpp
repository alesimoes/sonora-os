// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer and real sonora-plugin-host processes on drivers/fake
// (ADR-0012 checklist 5): what a client is told about a plug-in's host, end
// to end, through the same events and state block the interface reads.
//
//   server_crash_restart  a PluginParameterChange makes the crash test plugin
//                         crash on every block: the client gets a PluginFault
//                         naming the insert while it restarts, then one that
//                         says it stays down after its restarts, and the
//                         state block shows the slot faulted, not running.
//
// Bounded waits on observable state, as test_plugin_hosting does: the hosts
// are real processes on their own clocks.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/state_block.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/session.h"

using namespace sonora;
using namespace sonora::model;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr uint32_t kBlock = 128;
const std::string kDir = "test_plugin_hosting_server_session";
const char* const kCrash = "urn:sonora:test#crash";

uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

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

AddInsert insert_op(Id track, Id insert, uint8_t slot, const char* uri) {
    AddInsert op;
    op.track = track;
    op.insert = insert;
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, uri, uri, "test"};
    return op;
}

int scenario_server_crash_restart(const Args& a) {
    std::printf("server_crash_restart: a crash plugin set to crash on every block, through the server\n");
    std::filesystem::remove_all(kDir);
    SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = 2;
    cfg.ring_seconds = 0.5;
    cfg.playback.max_param_stores = 16;
    Session session(cfg);
    session.create_dirs();
    FakeBackend::Config bc;
    bc.devices = {FakeBackend::onboard()};
    bc.mode = FakeBackend::Mode::Thread;
    FakeBackend audio(bc);
    std::string error;
    check(audio.open({"sonora", 2, 2, 48000, ""}, session, error) && audio.activate(error), "fake backend up");
    session.disk().start();
    History h(new_session(SessionSettings{}));
    std::string e;
    h.apply(track_op(100, 101, "A"), e);
    h.apply(insert_op(100, 500, 0, kCrash), e);
    EngineControlServer::Options opts;
    opts.plugin_host = a.host;
    opts.plugin_bundles = a.bundles;
    opts.plugin_scan_at_start = false;
    opts.initial_document = std::make_shared<Snapshot>(h.current());
    {
        InProcessEngine engine(session, &audio, opts);
        check(engine.connect(error), "connected");
        api::Inbox in;
        bool saw_restarting_flag = false;
        const auto flags = [&] { return engine.state().track(0).inserts[0].flags; };
        const auto until = [&](const std::function<bool()>& pred, uint64_t ms) {
            const uint64_t end = now_ms() + ms;
            while (now_ms() < end) {
                engine.poll(in);
                saw_restarting_flag = saw_restarting_flag || (flags() & api::kInsertRestarting) != 0;
                if (pred()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            engine.poll(in);
            return pred();
        };
        check(until([&] { return (flags() & api::kInsertRunning) != 0; }, 20000), "the state block shows it running");
        check(until([&] { return engine.state().track(0).latency_frames == kBlock; }, 5000),
              "the playing plan binds the chain at 128");
        in.events.clear();

        api::PluginParameterChange c;
        c.insert = 500;
        c.key = "crash";
        c.value = 1.f;
        const uint64_t seq = engine.send(c);
        std::string last;
        bool restarting_event = false;
        const auto read_faults = [&] {
            for (const auto& ev : in.events) {
                if (ev.kind != api::EventKind::PluginFault || ev.insert != 500) continue;
                if (ev.text.find("restarting") != std::string::npos) restarting_event = true;
                if (!ev.text.empty()) last = ev.text;
            }
            in.events.clear();
        };
        const bool down = until(
            [&] {
                read_faults();
                // The fault event can arrive before the state block that
                // drops the last restart's Restarting flag; wait for both.
                const uint32_t f = flags();
                return last.find("restarts") != std::string::npos && (f & api::kInsertFaulted) != 0 &&
                       (f & (api::kInsertRunning | api::kInsertRestarting)) == 0;
            },
            30000);
        bool answered = false;
        for (const auto& r : in.replies) answered = answered || (r.seq == seq && r.result == DispatchResult::Ok);
        check(answered, "the change by key was Ok");
        std::printf("  last fault: %s\n", last.c_str());
        std::printf("  Restarting seen in the state block: %s\n", saw_restarting_flag ? "yes" : "no (between publishes)");
        check(restarting_event, "a PluginFault naming insert 500 said it was restarting");
        check(down, "then one saying it stays down after its restarts, and the slot shows faulted");
        check((flags() & api::kInsertRunning) == 0 && (flags() & api::kInsertRestarting) == 0,
              "  neither running nor restarting");
        check(last.find("slot A") != std::string::npos,
              "  the fault names the slot");
        engine.shutdown();
        audio.deactivate();
        engine.server().after_deactivate();
        session.stop();
    }
    std::filesystem::remove_all(kDir);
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
        std::fprintf(stderr, "usage: %s --host PATH --scenario NAME [--bundle DIR]...\n", argv[0]);
        return 2;
    }
    int rc = 2;
    if (a.scenario == "server_crash_restart") rc = scenario_server_crash_restart(a);
    else std::fprintf(stderr, "unknown scenario %s\n", a.scenario.c_str());
    if (rc == 0 && failures) rc = 1;
    std::printf("%s: %s\n", a.scenario.c_str(), rc == 0 ? "ok" : "FAILED");
    return rc;
}

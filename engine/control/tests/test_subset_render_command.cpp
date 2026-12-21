// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.render_subset on the control server (plan finisher.role_rack G1):
// implemented, and what it refuses at once, with its reason, before any
// render starts: a malformed argument, a strip the session does not have,
// a backwards range. The render itself is test_subset_render's.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/subset_render.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/session.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using namespace sonora;

// Polls until the reply to `seq` is in; bounded by polls, not by time.
const api::CommandReply* await(InProcessEngine& engine, api::Inbox& in, uint64_t seq) {
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const api::CommandReply& r : in.replies) {
            if (r.seq == seq) return &r;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return nullptr;
}

api::CommandRequest render(const std::string& argument) {
    api::CommandRequest r;
    r.command = api::kCommandRenderSubset;
    r.argument = argument;
    return r;
}

bool refused(const api::CommandReply* r, const char* words) {
    return r != nullptr && r->result == DispatchResult::Failed &&
           r->message.find(words) != std::string::npos;
}

void refuses_before_it_starts() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_subset_render_command";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    InProcessEngine engine(session, nullptr, EngineControlServer::Options{});
    std::string error;
    CHECK(engine.connect(error));
    const std::vector<std::string>& impl = engine.hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), api::kCommandRenderSubset) != impl.end());

    api::Inbox in;
    CHECK(refused(await(engine, in, engine.send(render("strips=trk:1"))), "missing"));
    CHECK(refused(await(engine, in, engine.send(render("strips=trk:4242 start_s=0 end_s=1 sends=include name=r"))),
                  "not a track"));
    CHECK(refused(await(engine, in, engine.send(render("strips=bus:4242 start_s=0 end_s=1 sends=private name=r"))),
                  "not a bus"));
    CHECK(refused(await(engine, in, engine.send(render("strips=trk:1 start_s=2 end_s=1 sends=include name=r"))),
                  "end_s"));
    CHECK(!fs::exists(dir / "session" / "Bounced Files" / "r.wav"));
    engine.shutdown();
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    refuses_before_it_starts();
    if (failures == 0) std::printf("subset_render_command: all passed\n");
    return failures == 0 ? 0 : 1;
}

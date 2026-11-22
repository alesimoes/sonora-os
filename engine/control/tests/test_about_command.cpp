// SPDX-License-Identifier: GPL-3.0-or-later
//
// about.get on the control server (ADR-0343, protocol 112): announced with
// the "about" capability, its Ok message the about.info text of this
// build's common/version values with the engine's protocol and the image
// build id the entry layer read; refused with an argument.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/about.h"
#include "sonora/api/messages.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/session.h"
#include "sonora/version.h"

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

api::CommandRequest about(const std::string& argument) {
    api::CommandRequest r;
    r.command = api::kCommandAboutGet;
    r.argument = argument;
    return r;
}

void answers_with_this_build() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_about_command";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    EngineControlServer::Options opts;
    opts.plugin_build_id = "20261122.abcdef123";
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    const std::vector<std::string>& caps = engine.hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityAbout) != caps.end());
    const std::vector<std::string>& impl = engine.hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), api::kCommandAboutGet) != impl.end());

    api::Inbox in;
    const api::CommandReply* r = await(engine, in, engine.send(about("")));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    if (r != nullptr) {
        api::AboutInfo info;
        std::string why;
        CHECK(api::decode_about_info(r->message, info, why));
        CHECK(info.version == version::version());
        CHECK(info.build_id == version::build_id());
        CHECK(info.commit_date == version::commit_date());
        CHECK(info.channel == version::channel());
        CHECK(info.protocol == api::kProtocolVersion);
        CHECK(info.license == "GPL-3.0-or-later");
        CHECK(info.image_build_id == "20261122.abcdef123");
    }

    r = await(engine, in, engine.send(about("verbose")));
    CHECK(r != nullptr && r->result == DispatchResult::Failed &&
          r->message.find("no argument") != std::string::npos);
    engine.shutdown();
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    answers_with_this_build();
    if (failures == 0) std::printf("about_command: all passed\n");
    return failures == 0 ? 0 : 1;
}

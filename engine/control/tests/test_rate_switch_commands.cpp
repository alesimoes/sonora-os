// SPDX-License-Identifier: GPL-3.0-or-later
//
// engine.rate.switch on the control server (ADR-0270, protocol 92): the
// command and the "engine.rate" capability come only with
// Options::switch_rate; the argument is checked before engine/app is asked;
// the rate already running restarts nothing; engine/app's refusal reaches
// the reply in its own words.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/engine_rate.h"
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

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

fs::path fresh(const char* what) {
    const fs::path p = fs::temp_directory_path() / (std::string("sonora_test_rate_switch_") + what);
    std::error_code ec;
    fs::remove_all(p, ec);
    return p;
}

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

api::CommandRequest switch_to(const std::string& argument) {
    api::CommandRequest r;
    r.command = api::kCommandSwitchRate;
    r.argument = argument;
    return r;
}

bool announces(const InProcessEngine& engine) {
    const std::vector<std::string>& caps = engine.hello().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityEngineRate) != caps.end();
}

void switches_through_engine_app() {
    const fs::path dir = fresh("server");
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    cfg.sample_rate = 48000;
    Session session(cfg);
    session.create_dirs();

    std::vector<uint32_t> asked;
    std::string refuse;
    EngineControlServer::Options opts;
    opts.switch_rate = [&](uint32_t rate, std::string& why) {
        asked.push_back(rate);
        if (refuse.empty()) return true;
        why = refuse;
        return false;
    };
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    CHECK(announces(engine));
    const std::vector<std::string>& impl = engine.hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), api::kCommandSwitchRate) != impl.end());

    api::Inbox in;
    const api::CommandReply* r = await(engine, in, engine.send(switch_to("44100")));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(asked.size() == 1 && asked[0] == 44100);

    // The running rate: Ok, and engine/app is not asked to restart.
    r = await(engine, in, engine.send(switch_to("48000")));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(asked.size() == 1);

    // Not a session rate: refused before engine/app.
    r = await(engine, in, engine.send(switch_to("22050")));
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, "22050 Hz"));
    CHECK(asked.size() == 1);

    refuse = "the audio server stayed at 48000 Hz";
    r = await(engine, in, engine.send(switch_to("96000")));
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, "stayed at 48000"));
    CHECK(asked.size() == 2 && asked[1] == 96000);
    engine.shutdown();

    // Without engine/app's switch: neither the capability nor the command.
    {
        SessionConfig bare_cfg = cfg;
        bare_cfg.dir = (dir / "bare").string();
        Session bare_session(bare_cfg);
        bare_session.create_dirs();
        InProcessEngine other(bare_session, nullptr, EngineControlServer::Options{});
        CHECK(other.connect(error));
        CHECK(!announces(other));
        api::Inbox o;
        r = await(other, o, other.send(switch_to("44100")));
        CHECK(r != nullptr && r->result != DispatchResult::Ok);
        other.shutdown();
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    switches_through_engine_app();
    if (failures == 0) std::printf("rate_switch_commands: all passed\n");
    return failures == 0 ? 0 : 1;
}

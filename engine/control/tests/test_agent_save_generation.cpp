// SPDX-License-Identifier: GPL-3.0-or-later
// The mix agent's save through the whole control server: the file it writes
// declares a generation above the session file and the autosave on disk. It
// used to declare 0, so at the next open an autosave from before the save was
// restored over it (2026-12-25).
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>

#include "sonora/api/agent_control.h"
#include "sonora/api/wire.h"
#include "sonora/closed_take.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/model/session_file.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_restore.h"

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
using namespace sonora::api;

const std::string kToken = "0123456789abcdef0123456789abcdef";

// Bounded by polls, not by time.
const CommandReply* await(InProcessEngine& engine, Inbox& in, uint64_t seq) {
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const CommandReply& r : in.replies) {
            if (r.seq == seq) return &r;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return nullptr;
}

uint64_t generation_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    uint64_t generation = 0;
    model::file_save_generation(s.str(), generation);
    return generation;
}

// The save is on the saver thread; the agent is told only that it started.
bool saved_as_generation(InProcessEngine& engine, Inbox& in, const fs::path& p, uint64_t want) {
    for (int i = 0; i < 20000 && generation_of(p) != want; ++i) {
        engine.poll(in);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return generation_of(p) == want;
}

std::string bytes_of(model::Snapshot s, const std::string& name, uint64_t generation) {
    s.settings.name = name;
    std::string bytes, error;
    CHECK(model::serialize(s, model::WriteInfo{"test", generation}, bytes, error));
    return bytes;
}

void an_agent_save_outranks_the_autosave_before_it() {
    const fs::path root = fs::temp_directory_path() / "sonora_test_agent_save_generation";
    std::error_code ec;
    fs::remove_all(root, ec);
    SessionConfig cfg;
    cfg.dir = (root / "start").string();
    cfg.track_count = 2;
    cfg.sample_rate = 48000;
    Session session(cfg);
    session.create_dirs();
    const model::Snapshot start = engine_document(session);

    const fs::path file = root / "Song" / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const std::string saved = bytes_of(start, "Song", 4);
    fs::create_directories(autosave.parent_path(), ec);
    std::ofstream(file, std::ios::binary) << saved;
    std::ofstream(autosave, std::ios::binary) << bytes_of(start, "Before the save", 5);

    EngineControlServer::Options opts;
    opts.agent.token = kToken;
    opts.autosave_period_ms = 0;   // the autosave stays the one written above
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    Inbox in;
    ModelRequest load;
    load.action = ModelAction::Load;
    load.op = wire::encode_load(file.string(), saved);
    const CommandReply* r = await(engine, in, engine.submit(load));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);

    r = await(engine, in,
              engine.send(agent_request(kCommandAgentBegin,
                                        "token\t" + kToken + "\nintent\tmix\nmode\tauto\njob\tgeneral")));
    AgentBeginReply begun;
    std::string why;
    CHECK(r != nullptr && r->result == DispatchResult::Ok &&
          decode_agent_begin_reply(r->message, begun, why));
    const AgentCommand save{begun.session, "session.save", "app.save", "", "because", -1};
    r = await(engine, in, engine.send(agent_request(kCommandAgentCommand, encode_agent_command(save))));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(saved_as_generation(engine, in, file, 6));

    // By generation alone: the times are made to say the opposite.
    fs::last_write_time(autosave, fs::last_write_time(file) + std::chrono::minutes(1), ec);
    session_restore::Newer newer;
    CHECK(!session_restore::newer_autosave(file.string(), newer) && newer.outdated.empty());

    r = await(engine, in, engine.send(agent_request(kCommandAgentCommand, encode_agent_command(save))));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(saved_as_generation(engine, in, file, 7));
    engine.shutdown();
    fs::remove_all(root, ec);
}

}  // namespace

int main() {
    an_agent_save_outranks_the_autosave_before_it();
    if (failures == 0) std::printf("agent_save_generation: ok\n");
    return failures == 0 ? 0 : 1;
}

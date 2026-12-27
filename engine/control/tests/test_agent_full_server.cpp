// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 through the whole control server: a client without the launch
// token gets nothing; the token's begin, naming no profile, is Full with no
// grant set at launch; it adds a track, then deletes it, the commit reply
// naming the deleted track, and one interface undo brings it back; the
// catalogue's track.delete is staged the same way, and a view command is
// relayed to the interfaces.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/agent_ui_relay.h"
#include "sonora/api/wire.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"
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
using namespace sonora::api;

const std::string kToken = "0123456789abcdef0123456789abcdef";

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
}

// The engine's two NotImplemented answers: a catalogue id with no handler
// (dispatch_result_text) and an interface-domain id it never runs.
bool not_implemented(const std::string& text) {
    return mentions(text, "not implemented") || mentions(text, "the engine does not run it");
}

std::string bare_begin(const std::string& token) {
    return "token\t" + token + "\nintent\tmix\nmode\tauto\njob\tgeneral";
}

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

struct Agent {
    InProcessEngine& engine;
    Inbox& in;
    std::string session;
    uint64_t base = 0;

    const CommandReply* ask(const char* command, const std::string& arg) {
        return await(engine, in, engine.send(agent_request(command, arg)));
    }
    bool begin() {
        const CommandReply* r = ask(kCommandAgentBegin, bare_begin(kToken));
        AgentBeginReply b;
        std::string why;
        if (r == nullptr || r->result != DispatchResult::Ok ||
            !decode_agent_begin_reply(r->message, b, why)) {
            return false;
        }
        session = b.session;
        base = b.base_revision;
        return true;
    }
    bool read(model::Snapshot& out) {
        const CommandReply* r = ask(kCommandAgentRead, encode_agent_session(session));
        model::Loaded loaded;
        model::LoadError error;
        if (r == nullptr || r->result != DispatchResult::Ok ||
            !model::deserialize(r->message, loaded, error)) {
            return false;
        }
        out = loaded.snapshot;
        return true;
    }
    bool apply(const char* tool, const model::Operation& op) {
        std::string bytes, why;
        if (!model::encode_operation(op, bytes, why)) return false;
        AgentApply a{session, tool, "because", {bytes}};
        const CommandReply* r = ask(kCommandAgentApply, encode_agent_apply(a));
        if (r != nullptr && r->result != DispatchResult::Ok) std::fprintf(stderr, "%s\n", r->message.c_str());
        return r != nullptr && r->result == DispatchResult::Ok;
    }
    const CommandReply* command(const char* tool, const char* id, const std::string& argument,
                                int32_t target) {
        AgentCommand c{session, tool, id, argument, "because", target};
        return ask(kCommandAgentCommand, encode_agent_command(c));
    }
    bool commit(AgentCommitReply& out) {
        AgentCommit c{session, base, "done"};
        const CommandReply* r = ask(kCommandAgentCommit, encode_agent_commit(c));
        std::string why;
        return r != nullptr && r->result == DispatchResult::Ok &&
               decode_agent_commit_reply(r->message, out, why);
    }
};

void full_by_default_and_undo_restores_a_deleted_track() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_agent_full_server";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 4;   // room to add one: capacity is fixed at start (ADR-0271)
    cfg.initial_tracks = 2;
    cfg.sample_rate = 48000;
    Session session(cfg);
    session.create_dirs();
    EngineControlServer::Options opts;
    opts.agent.token = kToken;   // the launch says nothing of a grant
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    Inbox in;

    const CommandReply* r = await(engine, in,
                                  engine.send(agent_request(kCommandAgentBegin,
                                                            bare_begin("not-the-token-not-the-token-0000"))));
    CHECK(r != nullptr && r->result != DispatchResult::Ok && r->message == kAgentToken);

    Agent agent{engine, in};
    CHECK(agent.begin());
    model::Snapshot staged;
    CHECK(agent.read(staged));
    const std::size_t tracks = staged.edit ? staged.edit->tracks.size() : 0;
    model::AddTrack add;
    add.track = staged.next_id;
    add.playlist = add.track + 1;
    add.name = "Agent Bass";
    add.playlist_name = "Agent Bass.01";
    add.mix.input = {0};
    CHECK(agent.apply("track.new", model::Operation(add)));
    AgentCommitReply done;
    CHECK(agent.commit(done) && done.removed.empty() && !done.review);

    CHECK(agent.begin());
    CHECK(agent.read(staged) && staged.edit->tracks.size() == tracks + 1);
    model::RemoveTrack remove;
    remove.track = add.track;
    CHECK(agent.apply("track.delete", model::Operation(remove)));
    CHECK(agent.commit(done) && !done.review && done.removed.size() == 1);
    CHECK(done.removed.size() == 1 && done.removed[0].find("Agent Bass") != std::string::npos);

    CHECK(agent.begin());
    CHECK(agent.read(staged) && staged.edit->tracks.size() == tracks);
    CHECK(agent.ask(kCommandAgentRollback, encode_agent_session(agent.session)) != nullptr);

    ModelRequest undo;
    undo.action = ModelAction::Undo;
    r = await(engine, in, engine.submit(undo));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(agent.begin());
    CHECK(agent.read(staged) && staged.edit->tracks.size() == tracks + 1);
    engine.shutdown();
    fs::remove_all(dir, ec);
}

// ADR-0380 E2/U2 on the wire: the catalogue's track.delete from the token
// client is staged, not held; the commit names the track under Removed and
// one undo brings it back. A view command reaches the interfaces as an
// InterfaceCommand event and changes nothing.
void track_delete_command_and_relay() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_agent_full_server_cmd";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 4;   // room to add one: capacity is fixed at start (ADR-0271)
    cfg.initial_tracks = 2;
    cfg.sample_rate = 48000;
    Session session(cfg);
    session.create_dirs();
    EngineControlServer::Options opts;
    opts.agent.token = kToken;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    Inbox in;
    Agent agent{engine, in};
    CHECK(agent.begin());
    model::Snapshot staged;
    CHECK(agent.read(staged) && staged.edit->tracks.size() == 2);
    const std::string first = staged.edit->tracks.empty() ? "" : staged.edit->tracks[0]->name;

    const CommandReply* r = agent.command("track.delete", "track.delete", "", 0);
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    AgentCommitReply done;
    CHECK(agent.commit(done) && !done.review && done.removed.size() == 1);
    CHECK(done.removed.size() == 1 && done.removed[0].find(first) != std::string::npos);
    CHECK(agent.begin() && agent.read(staged) && staged.edit->tracks.size() == 1);

    in.events.clear();
    r = agent.command("ui.command", "zoom.fit_session", "", -1);
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    bool relayed = false;
    for (int i = 0; i < 2000 && !relayed; ++i) {
        engine.poll(in);
        for (const EngineEvent& e : in.events) {
            InterfaceCommand c;
            std::string why;
            if (read_interface_command(e, c, why) && c.command == "zoom.fit_session") relayed = true;
        }
    }
    CHECK(relayed);
    // The interface's insert-chain edits are refused, never relayed.
    for (const char* id : {"slot.remove", "slot.bypass", "slot.move_up", "slot.move_down",
                           "slot.compare"}) {
        r = agent.command("ui.command", id, "", 0);
        CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, kAgentPolicy));
        r = agent.command(id, id, "", 0);
        CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, kAgentPolicy));
    }
    // ADR-0380 §8: the edit controller's commands (copy/paste, comping,
    // clip loop, snapshot/thin, range move/copy) are not staged yet; each
    // answers NotImplemented and the staged copy does not move.
    const uint64_t before = staged.revision;
    for (const char* id : {"edit.copy", "edit.paste", "edit.duplicate", "edit.repeat",
                           "comp.copy_to_main", "clip.loop", "automation.snapshot",
                           "automation.thin", "automation.write_selection",
                           "edit.move_range_up", "edit.move_range_down", "edit.copy_range_up",
                           "edit.copy_range_down"}) {
        r = agent.command(id, id, "", -1);
        if (r != nullptr && !not_implemented(r->message)) {
            std::fprintf(stderr, "%s answered %s\n", id, r->message.c_str());
        }
        CHECK(r != nullptr && r->result != DispatchResult::Ok && not_implemented(r->message));
    }
    r = agent.command("comp.new", "comp.new", "", 0);
    CHECK(r != nullptr && r->result != DispatchResult::Ok && not_implemented(r->message));
    CHECK(agent.read(staged) && staged.revision == before && staged.edit->tracks.size() == 1);
    CHECK(agent.ask(kCommandAgentRollback, encode_agent_session(agent.session)) != nullptr);

    ModelRequest undo;
    undo.action = ModelAction::Undo;
    r = await(engine, in, engine.submit(undo));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(agent.begin() && agent.read(staged) && staged.edit->tracks.size() == 2);
    engine.shutdown();
    fs::remove_all(dir, ec);
}

// ADR-0380 item 9: the agent takes its own commit back and puts it again,
// through the interface's undo; an operator's edit after it ends that.
void the_agent_undoes_its_own_commit_only() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_agent_full_server_undo";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 4;
    cfg.initial_tracks = 2;
    cfg.sample_rate = 48000;
    Session session(cfg);
    session.create_dirs();
    EngineControlServer::Options opts;
    opts.agent.token = kToken;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    Inbox in;
    Agent agent{engine, in};
    model::Snapshot staged;
    AgentCommitReply done;
    CHECK(agent.begin());
    const CommandReply* r = agent.command("track.delete", "track.delete", "", 0);
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    // Not in the file yet: a save now would leave the deletion out.
    r = agent.command("session.save", "app.save", "", -1);
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, "agent.commit"));
    CHECK(agent.commit(done) && agent.begin());
    CHECK(agent.read(staged) && staged.edit->tracks.size() == 1);

    r = agent.command("edit.undo", "edit.undo", "", -1);
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(agent.read(staged) && staged.edit->tracks.size() == 2);
    r = agent.command("edit.redo", "edit.redo", "", -1);
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(agent.read(staged) && staged.edit->tracks.size() == 1);

    ModelRequest rename;
    rename.action = ModelAction::Apply;
    model::SetTrackName name;
    name.track = staged.edit->tracks.empty() ? 0 : staged.edit->tracks[0]->id;
    name.name = "The operator's";
    CHECK(model::encode_operation(model::Operation(name), rename.op, error));
    r = await(engine, in, engine.submit(rename));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    r = agent.command("edit.undo", "edit.undo", "", -1);
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, kAgentPolicy));
    CHECK(agent.ask(kCommandAgentRollback, encode_agent_session(agent.session)) != nullptr);
    CHECK(agent.begin() && agent.read(staged) && staged.edit->tracks.size() == 1 &&
          staged.edit->tracks[0]->name == "The operator's");
    engine.shutdown();
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    full_by_default_and_undo_restores_a_deleted_track();
    track_delete_command_and_relay();
    the_agent_undoes_its_own_commit_only();
    if (failures == 0) std::printf("agent_full_server: ok\n");
    return failures == 0 ? 0 : 1;
}

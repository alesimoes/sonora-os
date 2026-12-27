// SPDX-License-Identifier: GPL-3.0-or-later
// The mix agent through the whole control server (ADR-0341 amended): a
// destructive agent.command from the token holder is held, Failed
// kAgentDestructive, and blocks the job's next command; the holder's own
// approve is refused; another client's approve runs it once and the job
// goes on. agent.measure on a session with nothing to render is refused at
// once rather than left unanswered.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "sonora/api/agent_control.h"
#include "sonora/command.h"
#include "sonora/api/wire.h"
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
using namespace sonora::api;

const std::string kToken = "0123456789abcdef0123456789abcdef";

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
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

bool await_audit(InProcessEngine& engine, Inbox& in, const std::string& tool, AgentVerdict not_this) {
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const EngineEvent& e : in.events) {
            AgentAudit a;
            std::string why;
            if (e.kind == EventKind::AgentAudit && agent_audit_from_event(e, a, why) &&
                a.tool == tool && a.verdict != not_this) {
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

// What a client attached late is sent, from the control thread.
class Greeted {
public:
    void take(EngineControlServer::Frame f) {
        const std::lock_guard<std::mutex> hold(lock_);
        frames_.push_back(std::move(f));
    }
    // Whether an AgentState AwaitingReview is among it.
    bool told_of_the_wait() {
        const std::lock_guard<std::mutex> hold(lock_);
        wire::Reassembler reassembler;
        for (const EngineControlServer::Frame& f : frames_) {
            std::string message, error;
            wire::Type type{};
            EngineEvent e;
            if (reassembler.add(*f, message, error) == wire::Reassembler::Result::Complete &&
                wire::peek_type(message, type) && type == wire::Type::EngineEvent &&
                wire::decode(message, e, error) && e.kind == EventKind::AgentState &&
                e.flags == static_cast<uint32_t>(AgentState::AwaitingReview)) {
                return true;
            }
        }
        return false;
    }

private:
    std::mutex lock_;
    std::vector<EngineControlServer::Frame> frames_;
};

void held_destructive_through_the_server() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_agent_server";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    cfg.sample_rate = 48000;
    Session session(cfg);
    session.create_dirs();
    EngineControlServer::Options opts;
    opts.agent = AgentGrant{kToken, true};
    InProcessEngine agent(session, nullptr, opts);
    std::string error;
    CHECK(agent.connect(error));
    // The operator: a second client, whose replies this test does not read.
    const EngineControlServer::ClientId op =
        agent.server().attach([](EngineControlServer::Frame) {}, {});

    Inbox in;
    AgentBegin b{kToken, "mix", AgentMode::Auto, AgentJob::General, AgentProfile::Full};
    const CommandReply* r =
        await(agent, in, agent.send(agent_request(kCommandAgentBegin, encode_agent_begin(b))));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    AgentBeginReply begun;
    std::string why;
    CHECK(r != nullptr && decode_agent_begin_reply(r->message, begun, why));
    const auto command = [&](const char* id) {
        // A Track id names its track (ADR-0348); the session has none, so
        // the key router refuses it after approval, which this test allows.
        const int32_t target = find_command(id)->target == CommandTarget::Track ? 0 : -1;
        AgentCommand c{begun.session, id, id, "", "why", target};
        return agent_request(kCommandAgentCommand, encode_agent_command(c));
    };

    r = await(agent, in, agent.send(command("track.commit")));
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, kAgentDestructive));
    r = await(agent, in, agent.send(command("transport.play")));
    CHECK(r != nullptr && r->result != DispatchResult::Ok &&
          mentions(r->message, kAgentAwaitingReview));

    // ADR-0380 item 9: an interface that attaches now is told that the job
    // waits, or its Approve button would never appear.
    const auto late = std::make_shared<Greeted>();
    agent.server().attach([late](EngineControlServer::Frame f) { late->take(std::move(f)); }, {});
    bool told = false;
    for (int i = 0; i < 20000 && !told; ++i) {
        agent.poll(in);
        told = late->told_of_the_wait();
        if (!told) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(told);

    const CommandRequest approve =
        agent_request(kCommandAgentApprove, encode_agent_session(begun.session));
    r = await(agent, in, agent.send(approve));
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, kAgentOperatorOnly));

    CommandRequest from_operator = approve;
    from_operator.seq = 1;
    std::string bytes;
    wire::encode(from_operator, bytes);
    std::vector<std::string> frames;
    CHECK(wire::split_frames(bytes, frames, error));
    for (std::string& f : frames) agent.server().deliver(op, std::move(f));
    // Run, or refused by the key router itself: either way out of the hold.
    CHECK(await_audit(agent, in, "track.commit", AgentVerdict::Staged));

    r = await(agent, in, agent.send(command("transport.stop")));
    CHECK(r != nullptr && !mentions(r->message, kAgentAwaitingReview));

    // An empty session has nothing to render: answered now, not deferred.
    r = await(agent, in,
              agent.send(agent_request(kCommandAgentMeasure, encode_agent_session(begun.session))));
    CHECK(r != nullptr && r->result != DispatchResult::Ok && mentions(r->message, "measure.render"));
    agent.shutdown();
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    held_destructive_through_the_server();
    if (failures == 0) std::printf("agent_server: ok\n");
    return failures == 0 ? 0 : 1;
}

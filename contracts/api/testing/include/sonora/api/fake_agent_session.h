// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session's fake (ADR-0337, ADR-0338): the agent.* commands over
// a live model::History, with a scratch copy of its document as the staged
// session. Stages with the real model::apply() and commits one Compound
// through History::apply(), so the fake has no second model path. Checks
// every call with api/agent_policy.h, as the engine will. Apart from
// FakeEngine so that it stays small; the engine slice (E1) and the tool
// server (T1) drive it in their tests.
//
// Plug-in parameter ranges (EQ gain, make-up, ceiling, wet, return
// high-pass) need the catalogue's descriptors: the engine checks those;
// the fake checks the strip, bus, send and VCA levels and the fader change.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_operator.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/messages.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"

namespace sonora::api::testing {

class FakeAgentSession {
public:
    struct Config {
        std::string token;   // what agent.begin must present
        AgentBudget budget;   // a Careful job's
        AgentBudget full_budget = agent_budget(AgentProfile::Full);
        AgentMeasure measure;   // what agent.measure answers
        // Whether the token grants the Full profile. ADR-0380: the launch
        // record grants it to the token the engine issued, so a test opts out.
        bool full_allowed = true;
        // Catalogue ids whose target file does not exist yet: an
        // on_overwrite kAgentHeldFileActs act among them runs at once. Any
        // other is taken to write over a file and held, the cautious
        // reading (the engine stats the real target).
        std::set<std::string> fresh;
        // agent.command's script: catalogue id -> the handler's reply
        // message. An id not here is refused as the engine refuses an
        // unknown command. Destructiveness comes from the id
        // (agent_command_destructive), not from the script.
        std::map<std::string, std::string> commands;
    };

    FakeAgentSession(model::History& live, Config config);

    // Any agent.* command. True: `text` is the reply's message. False:
    // `text` is the refusal, starting with a kAgent* word.
    bool command(const CommandRequest& r, std::string& text);
    // The operator's agent.approve, agent.reject and agent.choice (the
    // interface's client). command() refuses all three with
    // kAgentOperatorOnly, as the engine does for the client holding agent
    // rights, but for a choice that only asks.
    bool operator_command(const CommandRequest& r, std::string& text);

    // Transport: begin is refused while recording, and a commit asked while
    // recording is held and applied when this goes false.
    void set_recording(bool recording);

    AgentState state() const { return state_; }
    const std::vector<EngineEvent>& events() const { return events_; }
    const AgentUsage& usage() const { return usage_; }
    std::size_t staged_count() const { return members_.size(); }
    AgentProfile profile() const { return profile_; }
    // The current (or last) job's session id, as agent.begin answered it,
    // for an operator's approve in a test that drives the agent by MCP.
    std::string session() const { return "agent:" + std::to_string(number_); }
    // Every agent.command that ran, in order.
    const std::vector<AgentCommand>& ran() const { return ran_; }

private:
    bool begin(const std::string& arg, std::string& text);
    bool choose(const std::string& arg, std::string& text);
    bool run_command(const std::string& arg, std::string& text);
    bool hold_command(AgentCommand c, std::string& text);
    bool approve_command(std::string& text);
    void discard_held(const std::string& why);
    bool ran_command(AgentCommand c, const std::string& message, std::string& text);
    const AgentBudget& budget() const;
    bool apply(const std::string& arg, std::string& text);
    bool commit(const std::string& arg, std::string& text);
    bool finish_commit(std::string& text);
    bool commit_now(std::string& text);
    bool session_matches(const std::string& session, std::string& text) const;
    bool check_member(const std::string& tool, const model::Operation& op,
                      const std::string& kind, std::string& why) const;
    void audit(AgentVerdict verdict, const std::string& tool, const std::string& reason,
               const std::string& op);
    void set_state(AgentState s, const std::string& text);
    void close();

    model::History& live_;
    Config cfg_;
    bool open_ = false;
    bool recording_ = false;
    bool held_ = false;
    bool measured_ = false;
    bool awaiting_review_ = false;
    // The job staged a kAgentDestructiveOps member: its commit waits for
    // the operator in Auto too (ADR-0348).
    bool destructive_staged_ = false;
    // A destructive agent.command held for the operator (one at a time).
    bool command_held_ = false;
    AgentCommand held_command_;
    uint64_t held_revision_ = 0;   // the live document when it was held
    AgentChoice choice_;   // the operator's, for every job until changed
    AgentMode mode_ = AgentMode::Auto;
    AgentProfile profile_ = AgentProfile::Careful;
    std::vector<AgentCommand> ran_;
    uint64_t number_ = 0;
    uint64_t seq_ = 0;
    AgentJob job_ = AgentJob::General;
    std::string summary_;
    model::Snapshot base_;
    model::Snapshot staged_;
    std::vector<model::Member> members_;
    std::vector<std::string> diff_;
    std::vector<std::string> removed_;   // kAgentRemovingOps members, for the commit reply
    std::set<model::Id> created_;
    AgentUsage usage_;
    AgentState state_ = AgentState::Idle;
    std::vector<EngineEvent> events_;
};

}  // namespace sonora::api::testing

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's mix agent session (ADR-0337, ADR-0338, ADR-0341): the
// agent.* commands on the control thread, behaving as
// contracts/api/testing's FakeAgentSession does. Stages on a scratch copy
// of the document with model::apply(), commits one Compound through the
// host's edit path (the same checks and replicas an interface's Apply
// meets), so a job is one undo step.
//
// Client identity: the wire carries none, so the session remembers which
// client presented the token at agent.begin (the holder). Only the holder
// stages, commits and runs commands; approve and reject are refused from
// the holder (kAgentOperatorOnly) so the agent never approves itself.
//
// Profile grant (ADR-0341 §1): AgentGrant is the engine's launch
// configuration; AgentBegin.profile is only a request, refused kAgentPolicy
// when the grant does not admit Full.
//
// Grouped undo (plan R-3): model::History pushes one step per Compound and
// cannot group several, so a Full job's ops are capped at
// model::kMaxCompoundMembers (256) per commit; the agent commits a larger
// change in parts, one undo each.
//
// Control thread only: allocates, never reached from Session::process().
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/messages.h"
#include "sonora/model/operations.h"
#include "sonora/model/model.h"

namespace sonora {

// Beside the per-launch token: whether it grants the Full profile.
struct AgentGrant {
    std::string token;
    bool full = false;
};

// What the session needs of the engine. The server implements it; tests fake it.
class AgentHost {
public:
    virtual ~AgentHost() = default;
    virtual const model::Snapshot& document() const = 0;
    // An interface's Apply: every engine check, the replicas told. False, `why`.
    virtual bool apply_edit(const model::Operation& op, std::string& why) = 0;
    // A take open, asked for or still closing.
    virtual bool recording() const = 0;
    // agent.command: the catalogue command as the key router runs it.
    virtual bool run_command(const std::string& id, const std::string& argument,
                             std::string& message) = 0;
    // The staged copy rendered and measured (E2). False, `why`, when not available.
    virtual bool measure(const model::Snapshot& staged, api::AgentMeasure& out,
                         std::string& why) = 0;
    // AgentAudit and AgentState events, kept and sent to every client.
    virtual void post(const api::EngineEvent& e) = 0;
};

class AgentSession {
public:
    using ClientId = uint64_t;

    AgentSession(AgentHost& host, AgentGrant grant);

    // Whether a token was configured: without one nobody gets agent rights,
    // and the capability is not announced.
    bool enabled() const { return grant_.token.size() >= api::kAgentTokenMinBytes; }

    // Any agent.* command from client `from`. True: `text` is the reply's
    // message. False: the refusal, starting with a kAgent* word.
    bool command(ClientId from, const api::CommandRequest& r, std::string& text);

    // Each control turn: a commit held for recording is applied once no
    // take is in flight.
    void follow();
    // The kill switch: the open job is discarded, held or awaiting review
    // included; nothing reaches the document.
    void kill(const std::string& why);
    // The holder went away: a running job ends as a kill.
    void client_gone(ClientId id);
    // A session was opened: no job of the old one carries over.
    void session_opened() { kill("the session was closed"); }

    api::AgentState state() const { return state_; }
    bool open() const { return open_; }
    ClientId holder() const { return holder_; }
    api::AgentProfile profile() const { return profile_; }
    std::size_t staged_count() const { return members_.size(); }
    const api::AgentBudget& budget() const { return budget_; }

private:
    bool begin(ClientId from, const std::string& arg, std::string& text);
    bool operator_command(const api::CommandRequest& r, std::string& text);
    bool run_command(const std::string& arg, std::string& text);
    bool apply(const std::string& arg, std::string& text);
    bool measure(std::string& text);
    bool commit(const std::string& arg, std::string& text);
    bool commit_now(std::string& text);
    bool finish_commit(std::string& text);
    bool check_member(const std::string& tool, const model::Operation& op,
                      const std::string& kind, std::string& why) const;
    bool session_matches(const std::string& session, std::string& text) const;
    void audit(api::AgentVerdict verdict, const std::string& tool, const std::string& reason,
               const std::string& op);
    void set_state(api::AgentState s, const std::string& text);
    void close();

    AgentHost& host_;
    AgentGrant grant_;
    bool open_ = false;
    bool held_ = false;
    bool measured_ = false;
    bool awaiting_review_ = false;
    ClientId holder_ = 0;
    api::AgentMode mode_ = api::AgentMode::Auto;
    api::AgentJob job_ = api::AgentJob::General;
    api::AgentProfile profile_ = api::AgentProfile::Careful;
    api::AgentBudget budget_;
    uint64_t number_ = 0;
    uint64_t seq_ = 0;
    std::string summary_;
    model::Snapshot base_;
    model::Snapshot staged_;
    std::vector<model::Member> members_;
    std::vector<std::string> diff_;
    std::set<model::Id> created_;
    api::AgentUsage usage_;
    api::AgentState state_ = api::AgentState::Idle;
};

// The budget the engine admits for `profile`: agent_budget(), with ops
// capped at one Compound (R-3 fallback above).
api::AgentBudget engine_agent_budget(api::AgentProfile profile);

}  // namespace sonora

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
// Profile grant (ADR-0341 §1, ADR-0380 §1): AgentGrant is the engine's
// launch configuration and grants Full to the token it issued unless the
// launch says careful; AgentBegin.profile is only a request, refused
// kAgentPolicy when the grant does not admit Full.
//
// Holds (ADR-0380): agent.command holds only what api::agent_command_held()
// says; a kAgentStagedCommands pair becomes the operations the host builds,
// staged in the job like an agent.apply, and the commit reply lists every
// removing member.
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
#include "sonora/api/agent_operator.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/messages.h"
#include "sonora/model/operations.h"
#include "sonora/model/model.h"

namespace sonora {

// Beside the per-launch token: whether it grants the Full profile.
struct AgentGrant {
    std::string token;
    bool full = true;
};

// The operations a staged command stands for (ADR-0380 §4), built by the
// host on the job's staged copy. `covers`: they may lay audio over audio
// already on a playlist, so ADR-0348's review hold applies.
struct AgentStagedOps {
    std::vector<model::Operation> ops;
    bool covers = false;
    // The file the host wrote for these ops (an import's copy), or empty.
    // The session removes it when it refuses to stage them, so a refused
    // import leaves nothing in the session folder.
    std::string written;
};

// What the session needs of the engine. The server implements it; tests fake it.
class AgentHost {
public:
    virtual ~AgentHost() = default;
    virtual const model::Snapshot& document() const = 0;
    // An interface's Apply: every engine check, the replicas told. False, `why`.
    virtual bool apply_edit(const model::Operation& op, std::string& why) = 0;
    // The catalogue's descriptor of `ref`; false when it is not known.
    virtual bool plugin_info(const model::PluginRef& ref, api::PluginInfo& out) const = 0;
    // A take open, asked for or still closing.
    virtual bool recording() const = 0;
    // agent.command: the catalogue command as the key router runs it, on
    // the track index `target` for a CommandTarget::Track id, else -1
    // (ADR-0348; checked against the catalogue before this is called).
    virtual bool run_command(const std::string& id, const std::string& argument, int32_t target,
                             std::string& message) = 0;
    // agent.measure (E2): the staged copy rendered offline on a worker, never
    // the audio thread. start_measure() refuses at once (`why`) or starts;
    // poll_measure() is asked each control turn; cancel_measure() stops it
    // and the result is dropped.
    enum class MeasurePoll { Running, Done, Failed };
    virtual bool start_measure(const model::Snapshot& staged, std::string& why) = 0;
    virtual MeasurePoll poll_measure(api::AgentMeasure& out, std::string& why) = 0;
    virtual void cancel_measure() = 0;
    // Whether running `id` with `argument` writes over an existing file
    // (kAgentHeldFileActs' on_overwrite acts). True when it cannot tell.
    virtual bool file_overwrites(const std::string& id, const std::string& argument) const {
        (void)id;
        (void)argument;
        return true;
    }
    // A kAgentStagedCommands pair's operations on `staged` (ids from its
    // next_id). False, `why` starting with a kAgent* word. The engine may
    // copy a file here (an import); never on the audio thread.
    virtual bool staged_command_ops(const api::AgentCommand& c, const model::Snapshot& staged,
                                    AgentStagedOps& out, std::string& why) {
        (void)c;
        (void)staged;
        (void)out;
        why = std::string(api::kAgentPolicy) + ": this engine stages no command";
        return false;
    }
    // Milliseconds on a steady clock: bounds a measure render.
    virtual uint64_t now_ms() const = 0;
    // The reply to a command answered later (a measure render).
    virtual void reply(uint64_t client, uint64_t seq, bool ok, const std::string& text) = 0;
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
    // As below, the measure's reply left to the host's reply().
    // `deferred` true: no reply now, the host's reply() sends it
    // from follow() (agent.measure).
    bool command(ClientId from, const api::CommandRequest& r, std::string& text, bool& deferred);

    // Each control turn: a commit held for recording is applied once no
    // take is in flight; a measure render is collected, or ended past
    // kAgentMeasureLimitMs.
    void follow();
    // The kill switch: the open job is discarded, held or awaiting review
    // included; nothing reaches the document.
    void kill(const std::string& why);
    // The holder went away: a running job ends as a kill; one that waits for
    // the operator stays and ends when what waits is settled.
    void client_gone(ClientId id);
    // A session was opened: no job of the old one carries over.
    void session_opened() {
        kill("the session was closed");
        forget_steps();
    }

    api::AgentState state() const { return state_; }
    bool command_held() const { return command_held_; }
    bool measuring() const { return measuring_; }
    bool open() const { return open_; }
    ClientId holder() const { return holder_; }
    api::AgentProfile profile() const { return profile_; }
    std::size_t staged_count() const { return members_.size(); }
    const api::AgentBudget& budget() const { return budget_; }

private:
    bool begin(ClientId from, const std::string& arg, std::string& text);
    // agent.choice (agent_session_choice.cpp).
    bool choose(ClientId from, const std::string& arg, std::string& text);
    bool choice_admits(ClientId from, const api::AgentBegin& b, std::string& text) const;
    bool operator_command(const api::CommandRequest& r, std::string& text);
    bool settle(const api::CommandRequest& r, std::string& text);
    bool waits_for_operator() const { return awaiting_review_ || command_held_; }
    // Ends a job nobody can continue: its agent left while it waited, and
    // what waited is settled. Left open it would refuse every new job.
    void end_orphan();
    bool run_command(const std::string& arg, std::string& text);
    bool apply(const std::string& arg, std::string& text);
    bool start_measure(const api::CommandRequest& r, ClientId from, std::string& text);
    void follow_measure();
    void end_measure(bool ok, const std::string& text);
    bool hold_command(api::AgentCommand c, std::string& text);
    bool approve_command(std::string& text);
    void discard_held(const std::string& why);
    // edit.undo and edit.redo (agent_session_history.cpp).
    bool step_command(const api::AgentCommand& c, std::string& text);
    void committed(bool undoable);
    void forget_steps();
    bool ran_command(const api::AgentCommand& c, std::string& text);
    bool stage_command(const api::AgentCommand& c, std::string& text);
    // Checks and stages `ops` on the copy, all or none, audited under
    // `tool`. `minted`: the engine built them (a staged command), so the
    // AddSource it made from its own copy passes kAgentNeverOps; every other
    // check still runs. `lines` gets each member's display text.
    bool stage(const std::string& tool, const std::string& reason,
               const std::vector<model::Operation>& ops, bool minted, bool covers,
               std::vector<std::string>& lines, std::string& text);
    bool commit(const std::string& arg, std::string& text);
    bool commit_now(std::string& text);
    bool finish_commit(std::string& text);
    bool check_member(const std::string& tool, const model::Operation& op,
                      const std::string& kind, std::string& why) const;
    bool check_params(const model::Snapshot& at, const model::Operation& op,
                      std::string& why) const;
    bool session_matches(const std::string& session, std::string& text) const;
    void audit(api::AgentVerdict verdict, const std::string& tool, const std::string& reason,
               const std::string& op);
    void set_state(api::AgentState s, const std::string& text);
    void close();

    AgentHost& host_;
    AgentGrant grant_;
    // The operator's, for every job until changed, and the client it came from.
    api::AgentChoice choice_;
    bool choice_made_ = false;
    ClientId choice_from_ = 0;
    bool open_ = false;
    bool held_ = false;
    bool measured_ = false;
    bool awaiting_review_ = false;
    // A staged member is in kAgentDestructiveOps (ADR-0348 §2): the commit
    // waits for the operator's agent.approve in every mode and profile.
    bool destructive_staged_ = false;
    // A destructive agent.command held for the operator, one at a time,
    // with the live revision it was held at (approve re-checks it).
    bool command_held_ = false;
    api::AgentCommand held_command_;
    uint64_t held_revision_ = 0;
    // One measure render in flight; its reply goes to this request.
    bool measuring_ = false;
    ClientId measure_from_ = 0;
    uint64_t measure_seq_ = 0;
    uint64_t measure_started_ms_ = 0;
    ClientId holder_ = 0;
    bool holder_gone_ = false;
    // The revision agent.begin gave: agent.commit names it, and an undo in
    // the job moves base_ but not what the agent was told.
    uint64_t begin_revision_ = 0;
    // The document right after the agent's last undoable commit, and after
    // its undo of one; 0 when there is none.
    uint64_t undo_revision_ = 0;
    uint64_t redo_revision_ = 0;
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
    std::vector<std::string> removed_;   // kAgentRemovingOps members, for the commit reply
    std::set<model::Id> created_;
    api::AgentUsage usage_;
    api::AgentState state_ = api::AgentState::Idle;
};

// The budget the engine admits for `profile`: agent_budget(), with ops
// capped at one Compound (R-3 fallback above).
api::AgentBudget engine_agent_budget(api::AgentProfile profile);

// A measure render longer than this is cancelled and refused: the agent
// waits on its reply, and the plan's job wall is 20 minutes.
inline constexpr uint64_t kAgentMeasureLimitMs = 120000;

}  // namespace sonora

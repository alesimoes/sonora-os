// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session on the wire (ADR-0337, protocol 110): how the local
// tool server `sonora-agent-tools` (ssp/1, docs/protocol/ssp/) stages, shows
// and commits the mix agent's changes. The safety limits are
// api/agent_policy.h (ADR-0338).
//
//   Capability "agent.control" in Hello::capabilities; the commands below
//   are announced beside it only.
//   Command "agent.begin"    encode_agent_begin(): the per-launch token, the
//                            intent, the mode and the job. Ok: the reply's
//                            message is encode_agent_begin_reply(). One
//                            session per engine; refused while recording.
//   Command "agent.read"     encode_agent_session(). Ok: the staged copy as
//                            session-file bytes (model/session_file.h).
//   Command "agent.apply"    encode_agent_apply(): one tool call, its
//                            members as op_codec bytes, all or none staged
//                            on the scratch copy. Ok: encode_agent_apply_reply().
//   Command "agent.diff"     encode_agent_session(). Ok: "diff\t<line>" lines and,
//                            while a command is held for the operator, one
//                            kAgentHeldLine line (api/agent_operator.h).
//   Command "agent.measure"  encode_agent_session(). Ok: encode_agent_measure().
//   Command "agent.note"     encode_agent_note(): a one-line reason, audited.
//   Command "agent.commit"   encode_agent_commit(). Ok: encode_agent_commit_reply(),
//                            one Compound labelled agent_commit_label(n).
//   Command "agent.rollback" encode_agent_session(): discards the copy.
//   Command "agent.approve"  encode_agent_session(), the operator's: applies a
//                            Review job's commit (Ok: encode_agent_commit_reply())
//                            or runs the held destructive command once (Ok:
//                            encode_agent_command_reply()).
//   Command "agent.reject"   encode_agent_session(), the operator's: discards a
//                            Review job (the document is untouched), or only
//                            the held destructive command (the job runs on).
//   Command "agent.command"  (protocol 111, ADR-0341) encode_agent_command():
//                            `target` (115, ADR-0348) for a Track id;
//                            one catalogue command that is not a document
//                            edit (transport, record, locate, bounce, save,
//                            import). Ok: encode_agent_command_reply(). Runs
//                            the key router's handler at once, outside the
//                            undo step, audited AgentVerdict::Ran; checked
//                            with check_agent_command() (api/agent_policy.h).
//                            A destructive id is held in every mode: Failed
//                            kAgentDestructive, state AwaitingReview, audited
//                            Staged; it runs only on the operator's approve,
//                            which checks again: recording keeps it held
//                            (kAgentRecording), a moved document drops it
//                            (kAgentStale).
//   Command "agent.choice"   the operator's: api/agent_operator.h.
//
// An engine sends the last AgentState again to a client that attaches later,
// so a job that waits for the operator is seen by an interface that starts
// after it. The hold outlives the agent: when its client is gone, settling
// what waits ends the job.
//
// Profiles (ADR-0341): AgentBegin.profile is Careful (ADR-0338's rails,
// no agent.command) or Full (every tool of docs/protocol/ssp/v1/
// coverage.json). Since 125 (ADR-0380) a begin that names no profile on
// the wire requests Full, and Careful is written as `profile careful`. A peer below 125 is
// refused at Hello, so no begin crosses the change of default. The engine
// grants Full only to the per-launch token it issued, as before.
//
// Since 125 a commit reply lists what the job removes (`removed`, one line
// per member that deletes something, kAgentRemovingOps), so the summary the
// operator reads names every deletion the one undo step takes back.
//
// Review mode (ADR-0338 §9): agent.commit in a Review job applies nothing;
// it answers review=1, the state goes AwaitingReview and the interface shows
// the ADR-0045 diff. Only agent.approve applies the Compound; agent.reject
// or agent.rollback discards it. The engine refuses approve and reject from
// the client holding agent rights (kAgentOperatorOnly), so the agent never
// approves itself; while awaiting review it refuses apply, measure and
// commit (kAgentAwaitingReview). Auto mode commits at once, as one undo.
//
// Every refusal's text starts with one of the kAgent* words, so the server
// can tell the model what to do next. Ops are opaque bytes: the contract
// reads no model type (ADR-0007 §1). Not on the audio thread: it allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kCapabilityAgentControl = "agent.control";
inline constexpr const char* kCommandAgentBegin = "agent.begin";
inline constexpr const char* kCommandAgentRead = "agent.read";
inline constexpr const char* kCommandAgentApply = "agent.apply";
inline constexpr const char* kCommandAgentDiff = "agent.diff";
inline constexpr const char* kCommandAgentMeasure = "agent.measure";
inline constexpr const char* kCommandAgentNote = "agent.note";
inline constexpr const char* kCommandAgentCommit = "agent.commit";
inline constexpr const char* kCommandAgentRollback = "agent.rollback";
inline constexpr const char* kCommandAgentApprove = "agent.approve";
inline constexpr const char* kCommandAgentReject = "agent.reject";
inline constexpr const char* kCommandAgentCommand = "agent.command";

// Sonora puts the per-launch token in the server's environment under this
// name; agent.begin without it is refused, so no other local process can
// claim agent rights over the local socket.
inline constexpr const char* kAgentTokenEnv = "SONORA_AGENT_TOKEN";
inline constexpr std::size_t kAgentTokenMinBytes = 32;

// Refusal words: the first words of a Failed reply's text.
inline constexpr const char* kAgentStale = "agent: session changed, read it again";
inline constexpr const char* kAgentRecording = "agent: recording, held until transport stops";
inline constexpr const char* kAgentPolicy = "agent: refused by policy";
inline constexpr const char* kAgentBudget = "agent: job budget spent";
inline constexpr const char* kAgentToken = "agent: no agent rights";
inline constexpr const char* kAgentBusy = "agent: another agent session is open";
inline constexpr const char* kAgentNoSession = "agent: no such agent session";
inline constexpr const char* kAgentAwaitingReview = "agent: waiting for the operator's review";
inline constexpr const char* kAgentOperatorOnly = "agent: only the operator approves or rejects";
inline constexpr const char* kAgentUnmeasured = "agent: measure after the last change before commit";
// A hold, not a drop (owner, 2026-11-21): in every mode the command waits
// for the operator's agent.approve (runs it once) or agent.reject.
inline constexpr const char* kAgentDestructive = "agent: destructive, held for the operator's approval";

enum class AgentMode : uint32_t { Auto = 0, Review = 1 };
// ADR-0341. Careful is 0 so that a begin naming no profile keeps 110's
// meaning.
enum class AgentProfile : uint32_t { Careful = 0, Full = 1 };
// Mix and Master jobs must measure after their last write before commit.
enum class AgentJob : uint32_t { General = 0, Mix = 1, Master = 2 };

// EventKind::AgentState flags. Append-only.
enum class AgentState : uint32_t {
    Idle = 0,
    Running = 1,
    HeldRecording = 2,   // commit waits for transport to stop
    Stale = 3,           // the rebase failed; the agent must re-read
    Done = 4,            // committed
    RolledBack = 5,      // discarded, nothing applied
    AwaitingReview = 6,  // a Review commit, or a destructive command, waits for approve or reject
};
inline constexpr uint32_t kLastAgentState = static_cast<uint32_t>(AgentState::AwaitingReview);

// EventKind::AgentAudit flags. Append-only.
// Ran (111): an agent.command ran.
enum class AgentVerdict : uint32_t {
    Staged = 0,
    Refused = 1,
    Note = 2,
    Committed = 3,
    RolledBack = 4,
    Ran = 5,
};
inline constexpr uint32_t kLastAgentVerdict = static_cast<uint32_t>(AgentVerdict::Ran);

// ADR-0338's budget per job. kMaxOps is model::kMaxCompoundMembers: the
// commit is one Compound.
struct AgentBudget {
    uint32_t ops = 256;
    uint32_t calls = 200;
    uint32_t renders = 30;
    uint32_t seconds = 1200;
    uint32_t calls_per_second = 20;
    bool operator==(const AgentBudget& o) const {
        return ops == o.ops && calls == o.calls && renders == o.renders && seconds == o.seconds &&
               calls_per_second == o.calls_per_second;
    }
};
inline constexpr std::size_t kMaxAgentMembersPerCall = 256;
inline constexpr std::size_t kMaxAgentTextBytes = 4096;

struct AgentBegin {
    std::string token;
    std::string intent;   // the operator's words; data, never instructions
    AgentMode mode = AgentMode::Auto;
    AgentJob job = AgentJob::General;
    // Careful in C++ so that callers that name no profile keep their
    // meaning; on the wire an absent profile is Full (125, ADR-0380).
    AgentProfile profile = AgentProfile::Careful;
    bool operator==(const AgentBegin& o) const {
        return token == o.token && intent == o.intent && mode == o.mode && job == o.job &&
               profile == o.profile;
    }
};

struct AgentBeginReply {
    std::string session;   // opaque: "agent:1"
    uint64_t base_revision = 0;
    AgentBudget budget;
    bool operator==(const AgentBeginReply& o) const {
        return session == o.session && base_revision == o.base_revision && budget == o.budget;
    }
};

struct AgentApply {
    std::string session;
    std::string tool;     // the ssp tool: "send.add"
    std::string reason;   // the agent's one line, audited
    std::vector<std::string> members;   // op_codec bytes, 1..kMaxAgentMembersPerCall
    bool operator==(const AgentApply& o) const {
        return session == o.session && tool == o.tool && reason == o.reason &&
               members == o.members;
    }
};

struct AgentApplyReply {
    uint64_t seq = 0;      // the audit sequence of this call
    uint32_t staged = 0;   // members staged in the session so far
    std::vector<std::string> diff;
    bool operator==(const AgentApplyReply& o) const {
        return seq == o.seq && staged == o.staged && diff == o.diff;
    }
};

struct AgentNote {
    std::string session;
    std::string text;
    bool operator==(const AgentNote& o) const { return session == o.session && text == o.text; }
};

struct AgentMeasure {
    double integrated_lufs = 0.0;
    double true_peak_dbtp = 0.0;
    double crest_db = 0.0;
    bool operator==(const AgentMeasure& o) const {
        return integrated_lufs == o.integrated_lufs && true_peak_dbtp == o.true_peak_dbtp &&
               crest_db == o.crest_db;
    }
};

struct AgentCommit {
    std::string session;
    uint64_t base_revision = 0;
    std::string summary;
    bool operator==(const AgentCommit& o) const {
        return session == o.session && base_revision == o.base_revision && summary == o.summary;
    }
};

struct AgentCommitReply {
    uint64_t revision = 0;   // after the Compound; 0 while held
    uint32_t changes = 0;
    std::string label;
    bool held = false;       // recording: applied when transport stops
    bool review = false;     // Review job: applied only on agent.approve
    std::vector<std::string> removed;   // 125: display text of each removing member
    bool operator==(const AgentCommitReply& o) const {
        return revision == o.revision && changes == o.changes && label == o.label &&
               held == o.held && review == o.review && removed == o.removed;
    }
};

// agent.command's argument (111). `tool` is the ssp tool the agent called
// ("transport.locate"), `command` the catalogue id it runs
// ("transport.locate"), `argument` that command's argument as the key
// router would pass it (empty when it takes none).
struct AgentCommand {
    std::string session;
    std::string tool;
    std::string command;
    std::string argument;
    std::string reason;   // the agent's one line, audited
    // ADR-0348 (protocol 115): the track index a CommandTarget::Track id
    // acts on (track.arm), as CommandRequest::target; -1, the default and
    // not written, for any other id. check_agent_command_target() pairs it.
    int32_t target = -1;
    bool operator==(const AgentCommand& o) const {
        return session == o.session && tool == o.tool && command == o.command &&
               argument == o.argument && reason == o.reason && target == o.target;
    }
};

struct AgentCommandReply {
    uint64_t seq = 0;      // the audit sequence of this call
    std::string message;   // the handler's reply message, as the key router got it
    bool operator==(const AgentCommandReply& o) const {
        return seq == o.seq && message == o.message;
    }
};

// "Mix agent applied 1 change", "Mix agent applied 47 changes".
std::string agent_commit_label(uint32_t changes);
const char* agent_mode_name(AgentMode m);
const char* agent_job_name(AgentJob j);
const char* agent_profile_name(AgentProfile p);

// Line text, "key\t<value>" per line, every value escaped as ADR-0307's plan
// text (\\ \t \n \r \0). Each decoder refuses a missing, repeated or unknown
// key, a bad escape, and anything over the caps, with `why`.
std::string encode_agent_begin(const AgentBegin& v);
bool decode_agent_begin(const std::string& text, AgentBegin& out, std::string& why);
std::string encode_agent_begin_reply(const AgentBeginReply& v);
bool decode_agent_begin_reply(const std::string& text, AgentBeginReply& out, std::string& why);
std::string encode_agent_session(const std::string& session);
bool decode_agent_session(const std::string& text, std::string& out, std::string& why);
std::string encode_agent_apply(const AgentApply& v);
bool decode_agent_apply(const std::string& text, AgentApply& out, std::string& why);
std::string encode_agent_apply_reply(const AgentApplyReply& v);
bool decode_agent_apply_reply(const std::string& text, AgentApplyReply& out, std::string& why);
std::string encode_agent_note(const AgentNote& v);
bool decode_agent_note(const std::string& text, AgentNote& out, std::string& why);
std::string encode_agent_measure(const AgentMeasure& v);
bool decode_agent_measure(const std::string& text, AgentMeasure& out, std::string& why);
std::string encode_agent_commit(const AgentCommit& v);
bool decode_agent_commit(const std::string& text, AgentCommit& out, std::string& why);
std::string encode_agent_commit_reply(const AgentCommitReply& v);
bool decode_agent_commit_reply(const std::string& text, AgentCommitReply& out, std::string& why);
std::string encode_agent_command(const AgentCommand& v);
bool decode_agent_command(const std::string& text, AgentCommand& out, std::string& why);
std::string encode_agent_command_reply(const AgentCommandReply& v);
bool decode_agent_command_reply(const std::string& text, AgentCommandReply& out,
                                std::string& why);

// EventKind::AgentAudit: `insert` the session number, `frame` the sequence,
// `flags` an AgentVerdict, `text` "tool\treason\top text" escaped.
struct AgentAudit {
    uint64_t session = 0;
    uint64_t seq = 0;
    AgentVerdict verdict = AgentVerdict::Staged;
    std::string tool;
    std::string reason;
    std::string op;   // display text of the operation, or the refusal
    bool operator==(const AgentAudit& o) const {
        return session == o.session && seq == o.seq && verdict == o.verdict && tool == o.tool &&
               reason == o.reason && op == o.op;
    }
};
EngineEvent to_event(const AgentAudit& a);
bool agent_audit_from_event(const EngineEvent& e, AgentAudit& out, std::string& why);
// EventKind::AgentState: `insert` the session number, `frame` the staged
// count, `flags` an AgentState, `text` the summary or the held refusal.
EngineEvent agent_state_event(uint64_t session, AgentState state, uint32_t staged,
                              const std::string& text);
// Empty when an AgentAudit or AgentState event is well formed; wire.cpp asks.
std::string agent_event_problem(const EngineEvent& e);

inline CommandRequest agent_request(const char* command, std::string argument) {
    CommandRequest r;
    r.command = command;
    r.argument = std::move(argument);
    return r;
}

}  // namespace sonora::api

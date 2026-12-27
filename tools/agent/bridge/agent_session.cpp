// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_session.h"

#include <cmath>
#include <cstring>
#include <utility>

#include "../ssp/refusal.h"
#include "sonora/api/agent_operator.h"

namespace sonora::agent::bridge {
namespace {

using json::Value;
using Reply = EngineLink::Reply;

ssp::ToolResult ok(Value data) {
    ssp::ToolResult r;
    r.data = std::move(data);
    return r;
}

ssp::ToolResult refused(const char* word, std::string message) {
    ssp::ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = std::move(message);
    return r;
}

bool starts_with(const std::string& text, const char* word) {
    return text.compare(0, std::strlen(word), word) == 0;
}

Value integer(uint64_t n) { return Value::integer(static_cast<std::int64_t>(n)); }

// A non-finite reading (silence has no loudness) is null, never "nan".
Value reading(double x) {
    return std::isfinite(x) ? Value::number_lexeme(std::to_string(x)) : Value::null();
}

Value budget_value(const api::AgentBudget& b) {
    Value v = Value::object();
    v.set("ops", integer(b.ops));
    v.set("calls", integer(b.calls));
    v.set("renders", integer(b.renders));
    v.set("seconds", integer(b.seconds));
    v.set("calls_per_second", integer(b.calls_per_second));
    return v;
}

}  // namespace

AgentSession::AgentSession(EngineLink& link, std::string token, bool want_full,
                           policy::JobObserver& observer)
    : link_(link), token_(std::move(token)), want_full_(want_full), observer_(observer) {}

Reply AgentSession::ask(const char* command, const std::string& argument, std::string& text) {
    const Reply reply = link_.request(command, argument, text);
    if (reply == Reply::Lost || (reply == Reply::Refused && starts_with(text, api::kAgentNoSession)))
        end();
    return reply;
}

ssp::ToolResult AgentSession::failure(Reply reply, const std::string& text) {
    if (reply == Reply::Lost) return refused(ssp::kWordEngineLost, text);
    return refused(ssp::refusal_word(text), text);
}

ssp::ToolResult AgentSession::needs_session() const {
    return refused(api::kAgentNoSession, std::string(api::kAgentNoSession) +
                                             ": call agent_begin first");
}

void AgentSession::end() {
    if (session_.empty()) return;
    session_.clear();
    base_revision_ = 0;
    observer_.job_ended();
}

bool AgentSession::try_begin(const api::AgentBegin& b, std::string& text, Reply& reply) {
    reply = ask(api::kCommandAgentBegin, api::encode_agent_begin(b), text);
    return reply == Reply::Ok;
}

ssp::ToolResult AgentSession::begin(const std::string& intent, api::AgentMode mode,
                                    api::AgentJob job) {
    // The operator may have approved or rejected the job meanwhile; the engine
    // knows, and its "no such session" to any question ends it here too.
    if (open()) {
        std::string ignored;
        ask(api::kCommandAgentDiff, api::encode_agent_session(session_), ignored);
    }
    if (open()) return refused(api::kAgentBusy, std::string(api::kAgentBusy) +
                                                    ": commit or roll back the open one first");
    if (token_.size() < api::kAgentTokenMinBytes)
        return refused(api::kAgentToken, std::string(api::kAgentToken) +
                                             ": Sonora did not start this server");
    api::AgentBegin b;
    b.token = token_;
    b.intent = intent;
    b.mode = mode;
    b.job = job;
    b.profile = want_full_ ? api::AgentProfile::Full : api::AgentProfile::Careful;
    std::string text;
    Reply reply = Reply::Ok;
    bool began = try_begin(b, text, reply);
    // The engine's launch configuration decides Full; a token that grants
    // only Careful is refused with kAgentPolicy and the job runs careful.
    if (!began && b.profile == api::AgentProfile::Full && reply == Reply::Refused &&
        starts_with(text, api::kAgentPolicy)) {
        b.profile = api::AgentProfile::Careful;
        began = try_begin(b, text, reply);
    }
    if (!began) return failure(reply, text);

    api::AgentBeginReply r;
    std::string why;
    if (!api::decode_agent_begin_reply(text, r, why))
        return refused(ssp::kWordEngineLost, "the engine's begin reply does not parse: " + why);
    session_ = r.session;
    base_revision_ = r.base_revision;
    // The operator's choice may have replaced the mode this job asked for; an
    // engine without agent.choice refuses the question and runs it as asked.
    std::string choice_text;
    api::AgentChoiceState choice;
    if (ask(api::kCommandAgentChoice, "", choice_text) == Reply::Ok &&
        api::decode_agent_choice_state(choice_text, choice, why) && choice.session == session_) {
        mode = choice.job_mode;
    }
    job_ = policy::GrantedJob{b.profile, mode, job, r.budget};
    observer_.job_began(job_);

    Value data = Value::object();
    data.set("session", Value::string(r.session));
    data.set("profile", Value::string(api::agent_profile_name(b.profile)));
    data.set("mode", Value::string(api::agent_mode_name(mode)));
    data.set("job", Value::string(api::agent_job_name(job)));
    data.set("base_revision", integer(r.base_revision));
    data.set("budget", budget_value(r.budget));
    return ok(std::move(data));
}

ssp::ToolResult AgentSession::note(const std::string& text) {
    if (!open()) return needs_session();
    std::string reply_text;
    const Reply reply =
        ask(api::kCommandAgentNote, api::encode_agent_note(api::AgentNote{session_, text}), reply_text);
    return reply == Reply::Ok ? ok(Value::object()) : failure(reply, reply_text);
}

ssp::ToolResult AgentSession::diff() {
    if (!open()) return needs_session();
    std::string text;
    const Reply reply = ask(api::kCommandAgentDiff, api::encode_agent_session(session_), text);
    if (reply != Reply::Ok) return failure(reply, text);
    Value lines = Value::array();
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        if (!line.empty()) lines.push(Value::string(line));
        at = end + 1;
    }
    Value data = Value::object();
    data.set("lines", std::move(lines));
    return ok(std::move(data));
}

ssp::ToolResult AgentSession::measure() {
    if (!open()) return needs_session();
    std::string text, why;
    const Reply reply = ask(api::kCommandAgentMeasure, api::encode_agent_session(session_), text);
    if (reply != Reply::Ok) return failure(reply, text);
    api::AgentMeasure m;
    if (!api::decode_agent_measure(text, m, why))
        return refused(ssp::kWordEngineLost, "the engine's measurement does not parse: " + why);
    Value data = Value::object();
    data.set("integrated_lufs", reading(m.integrated_lufs));
    data.set("true_peak_dbtp", reading(m.true_peak_dbtp));
    data.set("crest_db", reading(m.crest_db));
    return ok(std::move(data));
}

ssp::ToolResult AgentSession::commit(const std::string& summary) {
    if (!open()) return needs_session();
    std::string text, why;
    const Reply reply = ask(api::kCommandAgentCommit,
                            api::encode_agent_commit(api::AgentCommit{session_, base_revision_, summary}),
                            text);
    if (reply != Reply::Ok) return failure(reply, text);
    api::AgentCommitReply r;
    if (!api::decode_agent_commit_reply(text, r, why))
        return refused(ssp::kWordEngineLost, "the engine's commit reply does not parse: " + why);
    Value data = Value::object();
    data.set("revision", integer(r.revision));
    data.set("changes", integer(r.changes));
    data.set("label", Value::string(r.label));
    data.set("held", Value::boolean(r.held));
    data.set("review", Value::boolean(r.review));
    // A Review job waits for the operator with the session open: the agent
    // may still roll it back, never approve it.
    if (!r.review) end();
    return ok(std::move(data));
}

ssp::ToolResult AgentSession::rollback() {
    if (!open()) return needs_session();
    std::string text;
    const Reply reply = ask(api::kCommandAgentRollback, api::encode_agent_session(session_), text);
    if (reply != Reply::Ok) return failure(reply, text);
    end();
    return ok(Value::object());
}

ssp::ToolResult AgentSession::apply(const std::string& tool, const std::string& reason,
                                    std::vector<std::string> members) {
    if (!open()) return needs_session();
    std::string text, why;
    const Reply reply = ask(api::kCommandAgentApply,
                            api::encode_agent_apply(api::AgentApply{session_, tool, reason,
                                                                    std::move(members)}),
                            text);
    if (reply != Reply::Ok) return failure(reply, text);
    api::AgentApplyReply r;
    if (!api::decode_agent_apply_reply(text, r, why))
        return refused(ssp::kWordEngineLost, "the engine's apply reply does not parse: " + why);
    Value diff = Value::array();
    for (const std::string& line : r.diff) diff.push(Value::string(line));
    Value data = Value::object();
    data.set("seq", integer(r.seq));
    data.set("staged", integer(r.staged));
    data.set("diff", std::move(diff));
    return ok(std::move(data));
}

ssp::ToolResult AgentSession::command(const std::string& tool, const std::string& command,
                                      const std::string& argument, const std::string& reason,
                                      int32_t target) {
    if (!open()) return needs_session();
    std::string text, why;
    const Reply reply = ask(api::kCommandAgentCommand,
                            api::encode_agent_command(
                                api::AgentCommand{session_, tool, command, argument, reason, target}),
                            text);
    if (reply != Reply::Ok) return failure(reply, text);
    api::AgentCommandReply r;
    if (!api::decode_agent_command_reply(text, r, why))
        return refused(ssp::kWordEngineLost, "the engine's command reply does not parse: " + why);
    Value data = Value::object();
    data.set("seq", integer(r.seq));
    data.set("message", Value::string(r.message));
    return ok(std::move(data));
}

bool AgentSession::read(std::string& bytes, ssp::ToolResult& refusal) {
    if (!open()) {
        refusal = needs_session();
        return false;
    }
    const Reply reply = ask(api::kCommandAgentRead, api::encode_agent_session(session_), bytes);
    if (reply == Reply::Ok) return true;
    refusal = failure(reply, bytes);
    bytes.clear();
    return false;
}

}  // namespace sonora::agent::bridge

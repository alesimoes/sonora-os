// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_agent_session.h"

#include <cmath>
#include <cstdlib>
#include <utility>

#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

namespace sonora::api::testing {

namespace {

// op_codec writes the kind first: {"op":"SetMix",...}.
std::string op_kind(const std::string& bytes) {
    const std::string head = "{\"op\":\"";
    if (bytes.compare(0, head.size(), head) != 0) return {};
    const std::size_t end = bytes.find('"', head.size());
    return end == std::string::npos ? std::string() : bytes.substr(head.size(), end - head.size());
}

// The Id a reach-limited operation touches, or 0.
model::Id touched(const model::Operation& op) {
    if (const auto* o = model::get_if<model::RemoveSend>(&op)) return o->send;
    if (const auto* o = model::get_if<model::RemoveInsert>(&op)) return o->insert;
    if (const auto* o = model::get_if<model::RemoveBus>(&op)) return o->bus;
    if (const auto* o = model::get_if<model::SetBusPath>(&op)) return o->bus;
    if (const auto* o = model::get_if<model::SetTrackName>(&op)) return o->track;
    if (const auto* o = model::get_if<model::SetTrackColour>(&op)) return o->track;
    return 0;
}

model::Id created(const model::Operation& op) {
    if (const auto* o = model::get_if<model::AddBus>(&op)) return o->bus;
    if (const auto* o = model::get_if<model::AddSend>(&op)) return o->send;
    if (const auto* o = model::get_if<model::AddInsert>(&op)) return o->insert;
    return 0;
}

uint64_t session_number(const std::string& s) {
    const std::string head = "agent:";
    if (s.compare(0, head.size(), head) != 0) return 0;
    return std::strtoull(s.c_str() + head.size(), nullptr, 10);
}

}  // namespace

FakeAgentSession::FakeAgentSession(model::History& live, Config config)
    : live_(live), cfg_(std::move(config)) {}

bool FakeAgentSession::command(const CommandRequest& r, std::string& text) {
    if (r.command == kCommandAgentApprove || r.command == kCommandAgentReject) {
        text = kAgentOperatorOnly;
        return false;
    }
    if (r.command == kCommandAgentBegin) return begin(r.argument, text);
    if (awaiting_review_ &&
        (r.command == kCommandAgentApply || r.command == kCommandAgentCommit ||
         r.command == kCommandAgentMeasure)) {
        text = kAgentAwaitingReview;
        return false;
    }
    if (r.command == kCommandAgentApply) return apply(r.argument, text);
    if (r.command == kCommandAgentCommit) return commit(r.argument, text);
    if (r.command == kCommandAgentNote) {
        AgentNote n;
        if (!decode_agent_note(r.argument, n, text) || !session_matches(n.session, text)) {
            return false;
        }
        audit(AgentVerdict::Note, "agent.note", n.text, "");
        text.clear();
        return true;
    }
    std::string session;
    if (!decode_agent_session(r.argument, session, text) || !session_matches(session, text)) {
        return false;
    }
    if (r.command == kCommandAgentRead) {
        model::WriteInfo info;
        info.written_by = "fake agent session";
        return model::serialize(staged_, info, text, text);
    }
    if (r.command == kCommandAgentDiff) {
        text.clear();
        for (const std::string& d : diff_) text += (text.empty() ? "" : "\n") + ("diff\t" + d);
        return true;
    }
    if (r.command == kCommandAgentMeasure) {
        if (!check_agent_budget(cfg_.budget, usage_, 0, true, text)) return false;
        ++usage_.calls;
        ++usage_.renders;
        measured_ = true;
        text = encode_agent_measure(cfg_.measure);
        return true;
    }
    if (r.command == kCommandAgentRollback) {
        audit(AgentVerdict::RolledBack, "agent.rollback", "", "");
        set_state(AgentState::RolledBack, "");
        close();
        text.clear();
        return true;
    }
    text = "agent: unknown command " + r.command;
    return false;
}

bool FakeAgentSession::operator_command(const CommandRequest& r, std::string& text) {
    std::string session;
    if (!decode_agent_session(r.argument, session, text) || !session_matches(session, text)) {
        return false;
    }
    if (!awaiting_review_) {
        text = std::string(kAgentNoSession) + ": nothing awaits review";
        return false;
    }
    if (r.command == kCommandAgentApprove) {
        awaiting_review_ = false;
        return commit_now(text);
    }
    if (r.command == kCommandAgentReject) {
        awaiting_review_ = false;
        audit(AgentVerdict::RolledBack, "agent.reject", "", "");
        set_state(AgentState::RolledBack, "");
        close();
        text.clear();
        return true;
    }
    text = "agent: unknown command " + r.command;
    return false;
}

bool FakeAgentSession::begin(const std::string& arg, std::string& text) {
    AgentBegin b;
    if (!decode_agent_begin(arg, b, text)) return false;
    if (cfg_.token.size() < kAgentTokenMinBytes || b.token != cfg_.token) {
        text = kAgentToken;
        return false;
    }
    if (open_) {
        text = kAgentBusy;
        return false;
    }
    if (recording_) {
        text = kAgentRecording;
        return false;
    }
    open_ = true;
    ++number_;
    job_ = b.job;
    mode_ = b.mode;
    awaiting_review_ = false;
    base_ = live_.current();
    staged_ = base_;
    members_.clear();
    diff_.clear();
    created_.clear();
    usage_ = {};
    measured_ = false;
    held_ = false;
    AgentBeginReply reply;
    reply.session = "agent:" + std::to_string(number_);
    reply.base_revision = base_.revision;
    reply.budget = cfg_.budget;
    text = encode_agent_begin_reply(reply);
    set_state(AgentState::Running, "");
    return true;
}

bool FakeAgentSession::check_member(const std::string& tool, const model::Operation& op,
                                    const std::string& kind, std::string& why) const {
    if (!check_agent_op(kind, tool, why)) return false;
    const AgentOpRule* rule = find_agent_op(kind);
    if (rule->reach == AgentReach::AgentCreated && created_.count(touched(op)) == 0) {
        why = std::string(kAgentPolicy) + ": " + kind + " only on what this agent session added";
        return false;
    }
    if (const auto* o = model::get_if<model::SetMix>(&op)) {
        if (!check_agent_value(AgentLimit::TrackFader, o->mix.gain_db, why)) return false;
        const model::TrackMix* before = base_.mix.find(o->mix.track);
        const double was = before != nullptr ? before->gain_db : 0.0;
        return check_agent_value(AgentLimit::FaderChange, o->mix.gain_db - was, why);
    }
    if (const auto* o = model::get_if<model::SetBusMix>(&op)) {
        return check_agent_value(AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    if (const auto* o = model::get_if<model::SetVcaMix>(&op)) {
        return check_agent_value(AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    if (const auto* o = model::get_if<model::SetSendMix>(&op)) {
        return check_agent_value(AgentLimit::SendLevel, o->mix.level_db, why);
    }
    if (const auto* o = model::get_if<model::AddSend>(&op)) {
        return check_agent_value(AgentLimit::SendLevel, o->mix.level_db, why);
    }
    if (const auto* o = model::get_if<model::AddBus>(&op)) {
        return check_agent_value(AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    return true;
}

bool FakeAgentSession::apply(const std::string& arg, std::string& text) {
    AgentApply a;
    if (!decode_agent_apply(arg, a, text) || !session_matches(a.session, text)) return false;
    if (!check_agent_budget(cfg_.budget, usage_, static_cast<uint32_t>(a.members.size()), false,
                            text)) {
        audit(AgentVerdict::Refused, a.tool, a.reason, text);
        return false;
    }
    ++usage_.calls;
    model::Snapshot work = staged_;
    std::vector<model::Member> added;
    std::vector<std::string> lines;
    std::set<model::Id> made;
    for (const std::string& bytes : a.members) {
        model::Operation op;
        std::string why;
        const bool ok = model::decode_operation(bytes, op, why) &&
                        check_member(a.tool, op, op_kind(bytes), why);
        model::Snapshot next;
        model::Member m;
        if (!ok || !model::apply(work, op, next, why) || !model::to_member(op, m)) {
            if (why.empty()) why = std::string(kAgentPolicy) + ": not one operation";
            text = why;
            audit(AgentVerdict::Refused, a.tool, a.reason, why);
            return false;
        }
        work = std::move(next);
        if (const model::Id id = created(op)) made.insert(id);
        lines.push_back(model::display_name(op));
        added.push_back(std::move(m));
    }
    staged_ = std::move(work);
    created_.insert(made.begin(), made.end());
    usage_.ops += static_cast<uint32_t>(added.size());
    for (auto& m : added) members_.push_back(std::move(m));
    measured_ = false;
    AgentApplyReply reply;
    for (const std::string& l : lines) {
        audit(AgentVerdict::Staged, a.tool, a.reason, l);
        diff_.push_back(l);
    }
    reply.seq = seq_;
    reply.staged = static_cast<uint32_t>(members_.size());
    reply.diff = lines;
    text = encode_agent_apply_reply(reply);
    return true;
}

bool FakeAgentSession::commit(const std::string& arg, std::string& text) {
    AgentCommit c;
    if (!decode_agent_commit(arg, c, text) || !session_matches(c.session, text)) return false;
    if (c.base_revision != base_.revision) {
        text = kAgentStale;
        return false;
    }
    if (!check_agent_commit(job_, measured_, text)) return false;
    summary_ = c.summary;
    if (mode_ == AgentMode::Review) {
        awaiting_review_ = true;
        set_state(AgentState::AwaitingReview, summary_);
        AgentCommitReply reply;
        reply.changes = static_cast<uint32_t>(members_.size());
        reply.label = agent_commit_label(reply.changes);
        reply.review = true;
        text = encode_agent_commit_reply(reply);
        return true;
    }
    return commit_now(text);
}

bool FakeAgentSession::commit_now(std::string& text) {
    if (recording_) {
        held_ = true;
        set_state(AgentState::HeldRecording, kAgentRecording);
        AgentCommitReply reply;
        reply.changes = static_cast<uint32_t>(members_.size());
        reply.label = agent_commit_label(reply.changes);
        reply.held = true;
        text = encode_agent_commit_reply(reply);
        return true;
    }
    return finish_commit(text);
}

// Rebase once: the staged members on the live document as it is now; the
// Compound is all or none, so a conflicting operator edit refuses it whole.
bool FakeAgentSession::finish_commit(std::string& text) {
    AgentCommitReply reply;
    reply.changes = static_cast<uint32_t>(members_.size());
    reply.label = agent_commit_label(reply.changes);
    if (!members_.empty()) {
        model::Compound compound;
        compound.ops = members_;
        compound.label = reply.label;
        std::string why;
        if (!live_.apply(model::Operation(std::move(compound)), why)) {
            text = std::string(kAgentStale) + ": " + why;
            set_state(AgentState::Stale, text);
            return false;
        }
    }
    reply.revision = live_.current().revision;
    audit(AgentVerdict::Committed, "agent.commit", summary_, reply.label);
    set_state(AgentState::Done, summary_);
    close();
    text = encode_agent_commit_reply(reply);
    return true;
}

void FakeAgentSession::set_recording(bool recording) {
    recording_ = recording;
    if (!recording && held_) {
        held_ = false;
        std::string ignored;
        finish_commit(ignored);
    }
}

bool FakeAgentSession::session_matches(const std::string& session, std::string& text) const {
    if (open_ && session_number(session) == number_) return true;
    text = kAgentNoSession;
    return false;
}

void FakeAgentSession::audit(AgentVerdict verdict, const std::string& tool,
                             const std::string& reason, const std::string& op) {
    AgentAudit a;
    a.session = number_;
    a.seq = ++seq_;
    a.verdict = verdict;
    a.tool = tool;
    a.reason = reason;
    a.op = op;
    events_.push_back(to_event(a));
}

void FakeAgentSession::set_state(AgentState s, const std::string& text) {
    state_ = s;
    events_.push_back(
        agent_state_event(number_, s, static_cast<uint32_t>(members_.size()), text));
}

void FakeAgentSession::close() {
    open_ = false;
    awaiting_review_ = false;
    members_.clear();
    diff_.clear();
    created_.clear();
}

}  // namespace sonora::api::testing

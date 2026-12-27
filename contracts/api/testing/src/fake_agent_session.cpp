// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_agent_session.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>

#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

namespace sonora::api::testing {

namespace {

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
    if (r.command == kCommandAgentChoice && r.argument.empty()) return choose("", text);
    if (r.command == kCommandAgentApprove || r.command == kCommandAgentReject ||
        r.command == kCommandAgentChoice) {
        text = kAgentOperatorOnly;
        return false;
    }
    if (r.command == kCommandAgentBegin) return begin(r.argument, text);
    if ((awaiting_review_ || command_held_) &&
        (r.command == kCommandAgentApply || r.command == kCommandAgentCommit ||
         r.command == kCommandAgentMeasure || r.command == kCommandAgentCommand)) {
        text = kAgentAwaitingReview;
        return false;
    }
    if (r.command == kCommandAgentApply) return apply(r.argument, text);
    if (r.command == kCommandAgentCommand) return run_command(r.argument, text);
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
        if (command_held_) text += (text.empty() ? "" : "\n") + agent_held_line(held_command_);
        return true;
    }
    if (r.command == kCommandAgentMeasure) {
        if (!check_agent_budget(budget(), usage_, 0, true, text)) return false;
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
    if (r.command == kCommandAgentChoice) return choose(r.argument, text);
    std::string session;
    if (!decode_agent_session(r.argument, session, text) || !session_matches(session, text)) {
        return false;
    }
    if (command_held_ && r.command == kCommandAgentApprove) return approve_command(text);
    if (command_held_ && r.command == kCommandAgentReject) {
        audit(AgentVerdict::Refused, "agent.reject", held_command_.reason,
              held_command_.command);
        discard_held("");
        text.clear();
        return true;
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

bool FakeAgentSession::choose(const std::string& arg, std::string& text) {
    if (!arg.empty()) {
        AgentChoice c;
        if (!decode_agent_choice(arg, c, text)) return false;
        if (open_) {
            text = std::string(kAgentPolicy) + ": the choice cannot change while a job is open";
            return false;
        }
        if (c.profile == AgentProfile::Full && !cfg_.full_allowed) {
            text = std::string(kAgentPolicy) + ": this launch grants the careful profile";
            return false;
        }
        if (c.mode) choice_.mode = c.mode;
        if (c.profile) choice_.profile = c.profile;
    }
    AgentChoiceState s;
    s.mode = choice_.mode;
    s.profile = choice_.profile.value_or(cfg_.full_allowed ? AgentProfile::Full
                                                           : AgentProfile::Careful);
    s.full_granted = cfg_.full_allowed;
    if (open_) {
        s.session = session();
        s.job_mode = mode_;
        s.job_profile = profile_;
    }
    text = encode_agent_choice_state(s);
    return true;
}

bool FakeAgentSession::begin(const std::string& arg, std::string& text) {
    AgentBegin b;
    if (!decode_agent_begin(arg, b, text)) return false;
    if (cfg_.token.size() < kAgentTokenMinBytes || b.token != cfg_.token) {
        text = kAgentToken;
        return false;
    }
    if (b.profile == AgentProfile::Full && !cfg_.full_allowed) {
        text = std::string(kAgentPolicy) + ": this token grants the careful profile";
        return false;
    }
    if (b.profile == AgentProfile::Full && choice_.profile == AgentProfile::Careful) {
        text = std::string(kAgentPolicy) + ": the operator chose the careful profile";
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
    mode_ = choice_.mode.value_or(b.mode);
    profile_ = b.profile;
    ran_.clear();
    awaiting_review_ = false;
    command_held_ = false;
    held_command_ = {};
    base_ = live_.current();
    staged_ = base_;
    members_.clear();
    diff_.clear();
    removed_.clear();
    created_.clear();
    usage_ = {};
    measured_ = false;
    held_ = false;
    destructive_staged_ = false;
    AgentBeginReply reply;
    reply.session = "agent:" + std::to_string(number_);
    reply.base_revision = base_.revision;
    reply.budget = budget();
    text = encode_agent_begin_reply(reply);
    set_state(AgentState::Running, "");
    return true;
}

const AgentBudget& FakeAgentSession::budget() const {
    return profile_ == AgentProfile::Full ? cfg_.full_budget : cfg_.budget;
}

// Not part of the undo step and acted at once, as the engine runs the key
// router's handler; the recording hold and the destructive hold are
// check_agent_command()'s.
bool FakeAgentSession::run_command(const std::string& arg, std::string& text) {
    AgentCommand c;
    if (!decode_agent_command(arg, c, text) || !session_matches(c.session, text)) return false;
    if (!check_agent_budget(budget(), usage_, 0, false, text)) {
        audit(AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    if (!check_agent_command_target(c.command, c.target, text)) {
        audit(AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    bool allowed = check_agent_command(profile_, mode_, c.tool, c.command, recording_, text);
    bool hold = !allowed && text.compare(0, std::char_traits<char>::length(kAgentDestructive),
                                         kAgentDestructive) == 0;
    // ADR-0380: a staged command, or a file act writing over nothing, runs.
    if (hold && !agent_command_held(c.tool, c.command, cfg_.fresh.count(c.command) == 0)) {
        hold = false;
        allowed = true;
        text.clear();
    }
    if (!allowed && !hold) {
        audit(AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    // A held save is the operator's to decide, never refused in its place.
    if (!hold && !check_agent_save(c.command, members_.size(), text)) {
        audit(AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    const auto script = cfg_.commands.find(c.command);
    if (script == cfg_.commands.end()) {
        text = "agent: unknown command " + c.command;
        audit(AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    ++usage_.calls;
    if (hold) {
        note_held_save(c, members_.size());
        return hold_command(std::move(c), text);
    }
    return ran_command(std::move(c), script->second, text);
}

// The engine keeps the command, never runs it here: only the operator's
// approve does. The reply stays Failed so an agent that ignores holds
// cannot mistake it for done.
bool FakeAgentSession::hold_command(AgentCommand c, std::string& text) {
    audit(AgentVerdict::Staged, c.tool, c.reason, c.command);
    command_held_ = true;
    held_revision_ = live_.current().revision;
    held_command_ = std::move(c);
    set_state(AgentState::AwaitingReview, text);
    return false;
}

// Approval is a second check, not a pass: the take or the document may
// have changed while the command waited. Recording keeps it held (approve
// again after the take); a changed document discards it (the agent re-reads).
bool FakeAgentSession::approve_command(std::string& text) {
    const AgentCommand& h = held_command_;
    std::string why;
    AgentUsage before = usage_;
    --before.calls;   // charged when it was held
    if (!check_agent_budget(budget(), before, 0, false, why) ||
        (!check_agent_command(profile_, mode_, h.tool, h.command, recording_, why) &&
         why.compare(0, std::char_traits<char>::length(kAgentDestructive), kAgentDestructive) !=
             0)) {
        audit(AgentVerdict::Refused, "agent.approve", h.reason, why);
        text = why;
        if (why.compare(0, std::char_traits<char>::length(kAgentRecording), kAgentRecording) != 0) {
            discard_held(why);
        }
        return false;
    }
    if (live_.current().revision != held_revision_) {
        text = std::string(kAgentStale) + ": the session changed while " + h.command + " waited";
        audit(AgentVerdict::Refused, "agent.approve", h.reason, text);
        discard_held(text);
        return false;
    }
    command_held_ = false;
    AgentCommand c = std::move(held_command_);
    held_command_ = {};
    const auto script = cfg_.commands.find(c.command);
    const bool ok = ran_command(std::move(c), script->second, text);
    set_state(AgentState::Running, "");
    return ok;
}

void FakeAgentSession::discard_held(const std::string& why) {
    command_held_ = false;
    held_command_ = {};
    set_state(AgentState::Running, why);
}

bool FakeAgentSession::ran_command(AgentCommand c, const std::string& message,
                                   std::string& text) {
    audit(AgentVerdict::Ran, c.tool, c.reason, c.command);
    AgentCommandReply reply;
    reply.seq = seq_;
    reply.message = message;
    ran_.push_back(std::move(c));
    text = encode_agent_command_reply(reply);
    return true;
}

bool FakeAgentSession::check_member(const std::string& tool, const model::Operation& op,
                                    const std::string& kind, std::string& why) const {
    if (!check_agent_op(profile_, kind, tool, why)) return false;
    const AgentOpRule* rule = find_agent_op(kind);
    if (profile_ == AgentProfile::Careful && rule->reach == AgentReach::AgentCreated &&
        created_.count(touched(op)) == 0) {
        why = std::string(kAgentPolicy) + ": " + kind + " only on what this agent session added";
        return false;
    }
    const AgentProfile p = profile_;
    if (const auto* o = model::get_if<model::SetMix>(&op)) {
        if (!check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why)) return false;
        const model::TrackMix* before = base_.mix.find(o->mix.track);
        const double was = before != nullptr ? before->gain_db : 0.0;
        return check_agent_value(p, AgentLimit::FaderChange, o->mix.gain_db - was, why);
    }
    if (const auto* o = model::get_if<model::SetBusMix>(&op)) {
        return check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    if (const auto* o = model::get_if<model::SetVcaMix>(&op)) {
        return check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    if (const auto* o = model::get_if<model::SetSendMix>(&op)) {
        return check_agent_value(p, AgentLimit::SendLevel, o->mix.level_db, why);
    }
    if (const auto* o = model::get_if<model::AddSend>(&op)) {
        return check_agent_value(p, AgentLimit::SendLevel, o->mix.level_db, why);
    }
    if (const auto* o = model::get_if<model::AddBus>(&op)) {
        return check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    return true;
}

bool FakeAgentSession::apply(const std::string& arg, std::string& text) {
    AgentApply a;
    if (!decode_agent_apply(arg, a, text) || !session_matches(a.session, text)) return false;
    if (!check_agent_budget(budget(), usage_, static_cast<uint32_t>(a.members.size()), false,
                            text)) {
        audit(AgentVerdict::Refused, a.tool, a.reason, text);
        return false;
    }
    ++usage_.calls;
    model::Snapshot work = staged_;
    std::vector<model::Member> added;
    std::vector<std::string> lines;
    std::set<model::Id> made;
    bool destructive = false;
    std::vector<std::string> removing;
    for (const std::string& bytes : a.members) {
        model::Operation op;
        std::string why;
        const bool ok = model::decode_operation(bytes, op, why) &&
                        check_member(a.tool, op, model::operation_name(op), why);
        model::Snapshot next;
        model::Member m;
        if (!ok || !model::apply(work, op, next, why) || !model::to_member(op, m)) {
            if (why.empty()) why = std::string(kAgentPolicy) + ": not one operation";
            text = why;
            audit(AgentVerdict::Refused, a.tool, a.reason, why);
            return false;
        }
        work = std::move(next);
        if (agent_op_destructive(model::operation_name(op))) destructive = true;
        if (agent_op_removes(model::operation_name(op))) removing.push_back(model::display_name(op));
        if (const model::Id id = created(op)) made.insert(id);
        lines.push_back(model::display_name(op));
        added.push_back(std::move(m));
    }
    staged_ = std::move(work);
    destructive_staged_ = destructive_staged_ || destructive;
    created_.insert(made.begin(), made.end());
    removed_.insert(removed_.end(), removing.begin(), removing.end());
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
    if (mode_ == AgentMode::Review || destructive_staged_) {
        awaiting_review_ = true;
        set_state(AgentState::AwaitingReview, summary_);
        AgentCommitReply reply;
        reply.changes = static_cast<uint32_t>(members_.size());
        reply.label = agent_commit_label(reply.changes);
        reply.review = true;
        reply.removed = removed_;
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
        reply.removed = removed_;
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
    reply.removed = removed_;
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
    destructive_staged_ = false;
    command_held_ = false;
    held_command_ = {};
    members_.clear();
    diff_.clear();
    removed_.clear();
    created_.clear();
}

}  // namespace sonora::api::testing

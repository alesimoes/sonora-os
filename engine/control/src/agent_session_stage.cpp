// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session's staging on the scratch copy and its commit: one
// Compound through the host's edit path, rebased once on the document as
// it is, held while a take is in flight.
#include <utility>

#include "sonora/agent_param_limits.h"
#include "sonora/agent_session.h"
#include "sonora/model/op_codec.h"

namespace sonora {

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

}  // namespace

bool AgentSession::check_member(const std::string& tool, const model::Operation& op,
                                const std::string& kind, std::string& why) const {
    using api::AgentLimit;
    if (!api::check_agent_op(profile_, kind, tool, why)) return false;
    const api::AgentOpRule* rule = api::find_agent_op(kind);
    if (profile_ == api::AgentProfile::Careful && rule != nullptr &&
        rule->reach == api::AgentReach::AgentCreated && created_.count(touched(op)) == 0) {
        why = std::string(api::kAgentPolicy) + ": " + kind + " only on what this agent session added";
        return false;
    }
    const api::AgentProfile p = profile_;
    if (const auto* o = model::get_if<model::SetMix>(&op)) {
        if (!api::check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why)) return false;
        const model::TrackMix* before = base_.mix.find(o->mix.track);
        const double was = before != nullptr ? before->gain_db : 0.0;
        return api::check_agent_value(p, AgentLimit::FaderChange, o->mix.gain_db - was, why);
    }
    if (const auto* o = model::get_if<model::SetBusMix>(&op)) {
        return api::check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    if (const auto* o = model::get_if<model::SetVcaMix>(&op)) {
        return api::check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    if (const auto* o = model::get_if<model::SetSendMix>(&op)) {
        return api::check_agent_value(p, AgentLimit::SendLevel, o->mix.level_db, why);
    }
    if (const auto* o = model::get_if<model::AddSend>(&op)) {
        return api::check_agent_value(p, AgentLimit::SendLevel, o->mix.level_db, why);
    }
    if (const auto* o = model::get_if<model::AddBus>(&op)) {
        return api::check_agent_value(p, AgentLimit::TrackFader, o->mix.gain_db, why);
    }
    return true;
}

// ADR-0338 §3 on the copy as staged so far, so an insert added earlier in
// the same apply is found.
bool AgentSession::check_params(const model::Snapshot& at, const model::Operation& op,
                                std::string& why) const {
    api::PluginInfo info;
    if (const auto* add = model::get_if<model::AddInsert>(&op)) {
        InsertOwner owner = InsertOwner::Track;
        if (add->track == model::kMasterOutput) owner = InsertOwner::Master;
        for (const model::Bus& b : at.edit->buses) {
            if (b.id == add->track) owner = InsertOwner::Return;
        }
        model::SetInsertParams values;
        values.insert = add->insert;
        values.params = add->params;
        const bool known = host_.plugin_info(add->plugin, info);
        return check_agent_params(profile_, values, owner, add->plugin.format,
                                  known ? &info : nullptr, why);
    }
    const auto* set = model::get_if<model::SetInsertParams>(&op);
    if (set == nullptr) return true;
    InsertOwner owner = InsertOwner::Unknown;
    const model::Insert* in = find_agent_insert(at, set->insert, owner);
    if (in == nullptr) return true;   // apply() refuses the unknown insert
    const bool known = host_.plugin_info(in->plugin, info);
    return check_agent_params(profile_, *set, owner, in->plugin.format, known ? &info : nullptr,
                              why);
}

bool AgentSession::apply(const std::string& arg, std::string& text) {
    api::AgentApply a;
    if (!api::decode_agent_apply(arg, a, text) || !session_matches(a.session, text)) return false;
    if (!api::check_agent_budget(budget_, usage_, static_cast<uint32_t>(a.members.size()), false,
                                 text)) {
        audit(api::AgentVerdict::Refused, a.tool, a.reason, text);
        return false;
    }
    ++usage_.calls;
    model::Snapshot work = staged_;
    std::vector<model::Member> added;
    std::vector<std::string> lines;
    std::set<model::Id> made;
    bool destructive = false;
    for (const std::string& bytes : a.members) {
        model::Operation op;
        std::string why;
        const bool ok = model::decode_operation(bytes, op, why) &&
                        check_member(a.tool, op, model::operation_name(op), why) &&
                        check_params(work, op, why);
        model::Snapshot next;
        model::Member m;
        if (!ok || !model::apply(work, op, next, why) || !model::to_member(op, m)) {
            if (why.empty()) why = std::string(api::kAgentPolicy) + ": not one operation";
            text = why;
            audit(api::AgentVerdict::Refused, a.tool, a.reason, why);
            return false;
        }
        work = std::move(next);
        if (api::agent_op_destructive(model::operation_name(op))) destructive = true;
        if (const model::Id id = created(op)) made.insert(id);
        lines.push_back(model::display_name(op));
        added.push_back(std::move(m));
    }
    staged_ = std::move(work);
    destructive_staged_ = destructive_staged_ || destructive;
    created_.insert(made.begin(), made.end());
    usage_.ops += static_cast<uint32_t>(added.size());
    for (auto& m : added) members_.push_back(std::move(m));
    measured_ = false;
    for (const std::string& l : lines) {
        audit(api::AgentVerdict::Staged, a.tool, a.reason, l);
        diff_.push_back(l);
    }
    api::AgentApplyReply reply;
    reply.seq = seq_;
    reply.staged = static_cast<uint32_t>(members_.size());
    reply.diff = lines;
    text = api::encode_agent_apply_reply(reply);
    return true;
}

bool AgentSession::commit(const std::string& arg, std::string& text) {
    api::AgentCommit c;
    if (!api::decode_agent_commit(arg, c, text) || !session_matches(c.session, text)) return false;
    if (c.base_revision != base_.revision) {
        text = api::kAgentStale;
        return false;
    }
    if (!api::check_agent_commit(job_, measured_, text)) return false;
    summary_ = c.summary;
    // A region placed, moved or trimmed can cover a recorded take: held for
    // the operator whatever the mode, as a Review job is (ADR-0348 §2).
    if (mode_ == api::AgentMode::Review || destructive_staged_) {
        awaiting_review_ = true;
        set_state(api::AgentState::AwaitingReview, summary_);
        api::AgentCommitReply reply;
        reply.changes = static_cast<uint32_t>(members_.size());
        reply.label = api::agent_commit_label(reply.changes);
        reply.review = true;
        text = api::encode_agent_commit_reply(reply);
        return true;
    }
    return commit_now(text);
}

bool AgentSession::commit_now(std::string& text) {
    if (host_.recording()) {
        held_ = true;
        set_state(api::AgentState::HeldRecording, api::kAgentRecording);
        api::AgentCommitReply reply;
        reply.changes = static_cast<uint32_t>(members_.size());
        reply.label = api::agent_commit_label(reply.changes);
        reply.held = true;
        text = api::encode_agent_commit_reply(reply);
        return true;
    }
    return finish_commit(text);
}

// Rebase once: the staged members on the document as it is now, through
// the host's edit path. The Compound is all or none, so a conflicting
// operator edit refuses it whole and the agent must read again.
bool AgentSession::finish_commit(std::string& text) {
    api::AgentCommitReply reply;
    reply.changes = static_cast<uint32_t>(members_.size());
    reply.label = api::agent_commit_label(reply.changes);
    if (!members_.empty()) {
        model::Compound compound;
        compound.ops = members_;
        compound.label = reply.label;
        std::string why;
        if (!host_.apply_edit(model::Operation(std::move(compound)), why)) {
            text = std::string(api::kAgentStale) + ": " + why;
            audit(api::AgentVerdict::Refused, "agent.commit", summary_, text);
            set_state(api::AgentState::Stale, text);
            return false;
        }
    }
    reply.revision = host_.document().revision;
    audit(api::AgentVerdict::Committed, "agent.commit", summary_, reply.label);
    set_state(api::AgentState::Done, summary_);
    close();
    text = api::encode_agent_commit_reply(reply);
    return true;
}

}  // namespace sonora

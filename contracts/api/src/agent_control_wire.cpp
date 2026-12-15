// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session's argument and reply text, and its two events
// (ADR-0337, protocol 110; the profile, 111). Apart from wire.cpp, which
// only asks agent_event_problem().
#include "sonora/api/agent_control.h"

#include <utility>

#include "agent_text.h"

namespace sonora::api {

using namespace agent_text;

std::string agent_commit_label(uint32_t changes) {
    return "Mix agent applied " + std::to_string(changes) +
           (changes == 1 ? " change" : " changes");
}

const char* agent_mode_name(AgentMode m) { return m == AgentMode::Review ? "review" : "auto"; }

const char* agent_job_name(AgentJob j) {
    switch (j) {
        case AgentJob::Mix: return "mix";
        case AgentJob::Master: return "master";
        default: return "general";
    }
}

const char* agent_profile_name(AgentProfile p) {
    return p == AgentProfile::Full ? "full" : "careful";
}

// Full, the default since 125 (ADR-0380), is not written.
std::string encode_agent_begin(const AgentBegin& v) {
    Fields f{{"token", v.token},
             {"intent", v.intent},
             {"mode", agent_mode_name(v.mode)},
             {"job", agent_job_name(v.job)}};
    if (v.profile != AgentProfile::Full) {
        f.emplace_back("profile", agent_profile_name(v.profile));
    }
    return join(f);
}

bool decode_agent_begin(const std::string& text, AgentBegin& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentBegin v;
    std::string mode, job;
    if (!k.only({"token", "intent", "mode", "job", "profile"}) || !k.one("token", v.token) ||
        !k.one("intent", v.intent) || !k.one("mode", mode) || !k.one("job", job)) {
        return false;
    }
    uint32_t m = 0, j = 0, p = static_cast<uint32_t>(AgentProfile::Full);
    if (!word(mode, "auto", "review", nullptr, m)) return k.fail("mode is auto or review");
    if (!word(job, "general", "mix", "master", j)) return k.fail("job is general, mix or master");
    const std::vector<std::string> profile = k.all("profile");
    if (profile.size() > 1) return k.fail("repeated profile");
    if (!profile.empty() && !word(profile[0], "careful", "full", nullptr, p)) {
        return k.fail("profile is careful or full");
    }
    v.mode = static_cast<AgentMode>(m);
    v.job = static_cast<AgentJob>(j);
    v.profile = static_cast<AgentProfile>(p);
    out = std::move(v);
    return true;
}

std::string encode_agent_begin_reply(const AgentBeginReply& v) {
    return join({{"session", v.session},
                 {"revision", std::to_string(v.base_revision)},
                 {"ops", std::to_string(v.budget.ops)},
                 {"calls", std::to_string(v.budget.calls)},
                 {"renders", std::to_string(v.budget.renders)},
                 {"seconds", std::to_string(v.budget.seconds)},
                 {"rate", std::to_string(v.budget.calls_per_second)}});
}

bool decode_agent_begin_reply(const std::string& text, AgentBeginReply& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentBeginReply v;
    if (!k.only({"session", "revision", "ops", "calls", "renders", "seconds", "rate"}) ||
        !k.one("session", v.session) || !k.u64("revision", v.base_revision) ||
        !k.u32("ops", v.budget.ops) || !k.u32("calls", v.budget.calls) ||
        !k.u32("renders", v.budget.renders) || !k.u32("seconds", v.budget.seconds) ||
        !k.u32("rate", v.budget.calls_per_second)) {
        return false;
    }
    if (v.session.empty()) return k.fail("empty session");
    out = std::move(v);
    return true;
}

std::string encode_agent_session(const std::string& session) {
    return join({{"session", session}});
}

bool decode_agent_session(const std::string& text, std::string& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    std::string s;
    if (!k.only({"session"}) || !k.one("session", s)) return false;
    if (s.empty()) return k.fail("empty session");
    out = std::move(s);
    return true;
}

std::string encode_agent_apply(const AgentApply& v) {
    Fields f{{"session", v.session}, {"tool", v.tool}, {"reason", v.reason}};
    for (const std::string& m : v.members) f.emplace_back("member", m);
    return join(f);
}

bool decode_agent_apply(const std::string& text, AgentApply& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentApply v;
    if (!k.only({"session", "tool", "reason", "member"}) || !k.one("session", v.session) ||
        !k.one("tool", v.tool) || !k.one("reason", v.reason)) {
        return false;
    }
    v.members = k.all("member");
    if (v.members.empty()) return k.fail("an apply carries at least one member");
    if (v.members.size() > kMaxAgentMembersPerCall) return k.fail("more than 256 members");
    for (const std::string& m : v.members) {
        if (m.empty()) return k.fail("an empty member");
    }
    out = std::move(v);
    return true;
}

std::string encode_agent_apply_reply(const AgentApplyReply& v) {
    Fields f{{"seq", std::to_string(v.seq)}, {"staged", std::to_string(v.staged)}};
    for (const std::string& d : v.diff) f.emplace_back("diff", d);
    return join(f);
}

bool decode_agent_apply_reply(const std::string& text, AgentApplyReply& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentApplyReply v;
    if (!k.only({"seq", "staged", "diff"}) || !k.u64("seq", v.seq) ||
        !k.u32("staged", v.staged)) {
        return false;
    }
    v.diff = k.all("diff");
    out = std::move(v);
    return true;
}

std::string encode_agent_note(const AgentNote& v) {
    return join({{"session", v.session}, {"note", v.text}});
}

bool decode_agent_note(const std::string& text, AgentNote& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentNote v;
    if (!k.only({"session", "note"}) || !k.one("session", v.session) || !k.one("note", v.text)) {
        return false;
    }
    if (v.text.find('\n') != std::string::npos) return k.fail("a note is one line");
    out = std::move(v);
    return true;
}

std::string encode_agent_measure(const AgentMeasure& v) {
    return join({{"lufs", real_text(v.integrated_lufs)},
                 {"peak", real_text(v.true_peak_dbtp)},
                 {"crest", real_text(v.crest_db)}});
}

bool decode_agent_measure(const std::string& text, AgentMeasure& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentMeasure v;
    if (!k.only({"lufs", "peak", "crest"}) || !k.real("lufs", v.integrated_lufs) ||
        !k.real("peak", v.true_peak_dbtp) || !k.real("crest", v.crest_db)) {
        return false;
    }
    out = v;
    return true;
}

std::string encode_agent_commit(const AgentCommit& v) {
    return join({{"session", v.session},
                 {"revision", std::to_string(v.base_revision)},
                 {"summary", v.summary}});
}

bool decode_agent_commit(const std::string& text, AgentCommit& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentCommit v;
    if (!k.only({"session", "revision", "summary"}) || !k.one("session", v.session) ||
        !k.u64("revision", v.base_revision) || !k.one("summary", v.summary)) {
        return false;
    }
    out = std::move(v);
    return true;
}

std::string encode_agent_commit_reply(const AgentCommitReply& v) {
    Fields f{{"revision", std::to_string(v.revision)},
             {"changes", std::to_string(v.changes)},
             {"label", v.label},
             {"held", v.held ? "1" : "0"},
             {"review", v.review ? "1" : "0"}};
    for (const std::string& r : v.removed) f.emplace_back("removed", r);
    return join(f);
}

bool decode_agent_commit_reply(const std::string& text, AgentCommitReply& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentCommitReply v;
    uint32_t held = 0;
    uint32_t review = 0;
    if (!k.only({"revision", "changes", "label", "held", "review", "removed"}) ||
        !k.u64("revision", v.revision) || !k.u32("changes", v.changes) ||
        !k.one("label", v.label) || !k.u32("held", held, 1) || !k.u32("review", review, 1)) {
        return false;
    }
    if (held == 1 && review == 1) {
        why = "a commit reply is held or awaiting review, not both";
        return false;
    }
    v.held = held == 1;
    v.review = review == 1;
    v.removed = k.all("removed");
    if (v.removed.size() > v.changes) return k.fail("more removed lines than changes");
    out = std::move(v);
    return true;
}

EngineEvent to_event(const AgentAudit& a) {
    EngineEvent e;
    e.kind = EventKind::AgentAudit;
    e.insert = a.session;
    e.frame = a.seq;
    e.flags = static_cast<uint32_t>(a.verdict);
    e.text = escape(a.tool) + '\t' + escape(a.reason) + '\t' + escape(a.op);
    return e;
}

bool agent_audit_from_event(const EngineEvent& e, AgentAudit& out, std::string& why) {
    why = agent_event_problem(e);
    if (!why.empty()) return false;
    if (e.kind != EventKind::AgentAudit) {
        why = "agent: not an audit event";
        return false;
    }
    const std::size_t t1 = e.text.find('\t');
    const std::size_t t2 = e.text.find('\t', t1 + 1);
    AgentAudit a;
    a.session = e.insert;
    a.seq = e.frame;
    a.verdict = static_cast<AgentVerdict>(e.flags);
    if (!unescape(e.text.substr(0, t1), a.tool) ||
        !unescape(e.text.substr(t1 + 1, t2 - t1 - 1), a.reason) ||
        !unescape(e.text.substr(t2 + 1), a.op)) {
        why = "agent: a bad escape in an audit event";
        return false;
    }
    out = std::move(a);
    return true;
}

EngineEvent agent_state_event(uint64_t session, AgentState state, uint32_t staged,
                              const std::string& text) {
    EngineEvent e;
    e.kind = EventKind::AgentState;
    e.insert = session;
    e.frame = staged;
    e.flags = static_cast<uint32_t>(state);
    e.text = text;
    return e;
}

std::string agent_event_problem(const EngineEvent& e) {
    if (e.kind == EventKind::AgentAudit) {
        if (e.flags > kLastAgentVerdict) {
            return "an agent audit with verdict " + std::to_string(e.flags) +
                   " this version does not define";
        }
        const std::size_t t1 = e.text.find('\t');
        if (t1 == std::string::npos || e.text.find('\t', t1 + 1) == std::string::npos ||
            e.text.find('\t', e.text.find('\t', t1 + 1) + 1) != std::string::npos) {
            return "an agent audit's text is tool, reason and operation";
        }
    } else if (e.kind == EventKind::AgentState) {
        if (e.flags > kLastAgentState) {
            return "an agent state " + std::to_string(e.flags) + " this version does not define";
        }
        if (e.frame > UINT32_MAX) return "an agent state with more staged operations than a job";
    }
    return {};
}

}  // namespace sonora::api

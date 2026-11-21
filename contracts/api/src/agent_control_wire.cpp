// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session's argument and reply text, and its two events
// (ADR-0337, protocol 110). Apart from wire.cpp, which only asks
// agent_event_problem().
#include "sonora/api/agent_control.h"

#include <cerrno>
#include <cmath>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace sonora::api {

namespace {

using Fields = std::vector<std::pair<std::string, std::string>>;

std::string escape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (const char c : s) {
        switch (c) {
            case '\\': o += "\\\\"; break;
            case '\t': o += "\\t"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\0': o += "\\0"; break;
            default: o += c;
        }
    }
    return o;
}

bool unescape(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') {
            out += s[i];
            continue;
        }
        if (++i == s.size()) return false;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case '0': out += '\0'; break;
            default: return false;
        }
    }
    return true;
}

std::string join(const Fields& f) {
    std::string s;
    for (const auto& kv : f) {
        if (!s.empty()) s += '\n';
        s += kv.first + '\t' + escape(kv.second);
    }
    return s;
}

bool split(const std::string& text, Fields& out, std::string& why) {
    out.clear();
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            why = "agent: \"" + line + "\" is not key<tab>value";
            return false;
        }
        std::string v;
        if (!unescape(line.substr(tab + 1), v)) {
            why = "agent: a bad escape in " + line.substr(0, tab);
            return false;
        }
        if (v.size() > (std::size_t{1} << 20)) {
            why = "agent: " + line.substr(0, tab) + " is too long";
            return false;
        }
        out.emplace_back(line.substr(0, tab), std::move(v));
    }
    return true;
}

// Reads the keys of one message: each `single` key once, `repeated` any
// number of times, nothing else.
class Keys {
public:
    Keys(const Fields& f, std::string& why) : f_(f), why_(why) {}

    bool only(std::initializer_list<const char*> known) {
        for (const auto& kv : f_) {
            bool ok = false;
            for (const char* k : known) ok = ok || kv.first == k;
            if (!ok) return fail("unknown key \"" + kv.first + "\"");
        }
        return true;
    }
    bool one(const char* key, std::string& out, std::size_t cap = kMaxAgentTextBytes) {
        int n = 0;
        for (const auto& kv : f_) {
            if (kv.first == key) {
                ++n;
                out = kv.second;
            }
        }
        if (n != 1) return fail(std::string(n == 0 ? "missing " : "repeated ") + key);
        if (out.size() > cap) return fail(std::string(key) + " over its cap");
        return true;
    }
    bool u64(const char* key, uint64_t& out) {
        std::string v;
        if (!one(key, v)) return false;
        if (v.empty() || v.size() > 19 || v.find_first_not_of("0123456789") != std::string::npos) {
            return fail(std::string(key) + " is a number, not \"" + v + "\"");
        }
        out = std::strtoull(v.c_str(), nullptr, 10);
        return true;
    }
    bool u32(const char* key, uint32_t& out, uint32_t max = UINT32_MAX) {
        uint64_t n = 0;
        if (!u64(key, n)) return false;
        if (n > max) return fail(std::string(key) + " out of range");
        out = static_cast<uint32_t>(n);
        return true;
    }
    bool real(const char* key, double& out) {
        std::string v;
        if (!one(key, v)) return false;
        char* end = nullptr;
        errno = 0;
        out = std::strtod(v.c_str(), &end);
        if (v.empty() || *end != '\0' || errno != 0 || !std::isfinite(out)) {
            return fail(std::string(key) + " is a finite number, not \"" + v + "\"");
        }
        return true;
    }
    std::vector<std::string> all(const char* key) const {
        std::vector<std::string> out;
        for (const auto& kv : f_) {
            if (kv.first == key) out.push_back(kv.second);
        }
        return out;
    }
    bool fail(const std::string& what) {
        why_ = "agent: " + what;
        return false;
    }

private:
    const Fields& f_;
    std::string& why_;
};

std::string real_text(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

bool word(const std::string& v, const char* a, const char* b, const char* c, uint32_t& out) {
    const char* names[] = {a, b, c};
    for (uint32_t i = 0; i < 3; ++i) {
        if (names[i] != nullptr && v == names[i]) {
            out = i;
            return true;
        }
    }
    return false;
}

}  // namespace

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

std::string encode_agent_begin(const AgentBegin& v) {
    return join({{"token", v.token},
                 {"intent", v.intent},
                 {"mode", agent_mode_name(v.mode)},
                 {"job", agent_job_name(v.job)}});
}

bool decode_agent_begin(const std::string& text, AgentBegin& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentBegin v;
    std::string mode, job;
    if (!k.only({"token", "intent", "mode", "job"}) || !k.one("token", v.token) ||
        !k.one("intent", v.intent) || !k.one("mode", mode) || !k.one("job", job)) {
        return false;
    }
    uint32_t m = 0, j = 0;
    if (!word(mode, "auto", "review", nullptr, m)) return k.fail("mode is auto or review");
    if (!word(job, "general", "mix", "master", j)) return k.fail("job is general, mix or master");
    v.mode = static_cast<AgentMode>(m);
    v.job = static_cast<AgentJob>(j);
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
    return join({{"revision", std::to_string(v.revision)},
                 {"changes", std::to_string(v.changes)},
                 {"label", v.label},
                 {"held", v.held ? "1" : "0"},
                 {"review", v.review ? "1" : "0"}});
}

bool decode_agent_commit_reply(const std::string& text, AgentCommitReply& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentCommitReply v;
    uint32_t held = 0;
    uint32_t review = 0;
    if (!k.only({"revision", "changes", "label", "held", "review"}) ||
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

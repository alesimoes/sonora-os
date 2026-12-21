// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Track Finisher's status and Learn on the wire (ADR-0356 section 15,
// plan finisher.role_rack C1, protocol 128).
//
//   Command "finisher.status"  argument: "insert=<id>"
//     The reply's text is format_finisher_status(): the engine (classic or
//     modern), the role, the Learn state, the total latency and one line
//     per path {id, peak and RMS dB, eco, gated off, latency}. The engine
//     reads it from the plug-in's lock-free status block (finisher/modern/
//     status.h); a Classic instance answers engine=classic with no paths.
//   Command "finisher.learn"   argument:
//           "insert=<id>|all [start_s=<s> end_s=<s>] [revert=1]"
//     Runs the Learn adapter of plugins/analyze (finisher_learn.h) off the
//     audio thread on the range (the whole session without one) and writes
//     the learn_* parameters of every Modern Finisher named in ONE atomic
//     batched parameter write (one SetInsertParams). The reply is
//     format_finisher_learn_result(): every parameter's before and after.
//     SetInsertParams is outside the undo history by design, so the way
//     back is revert=1: one more atomic write of the last Learn's `before`
//     values on the same inserts (no range with it). A Classic instance is
//     refused, never silently skipped; `all` skips the Classic ones.
//
// Not on the audio thread: these allocate.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCommandFinisherStatus = "finisher.status";
inline constexpr const char* kCommandFinisherLearn = "finisher.learn";
inline constexpr const char* kFinisherAllInserts = "all";
// Mirrors finisher::modern::kMaxPaths; a reply with more is refused.
inline constexpr std::size_t kFinisherMaxPaths = 6;

enum class FinisherEngine { Classic, Modern };
enum class FinisherLearnState { Idle, Running, Applied, Failed };

struct FinisherPathStatus {
    std::string id;
    float peak_db = -120.0f;
    float rms_db = -120.0f;
    bool eco = false;
    bool gated_off = false;
    uint32_t latency_samples = 0;
};

struct FinisherStatus {
    FinisherEngine engine = FinisherEngine::Classic;
    std::string role;   // empty: no role
    FinisherLearnState learn = FinisherLearnState::Idle;
    uint32_t total_latency_samples = 0;
    std::vector<FinisherPathStatus> paths;
};

struct FinisherLearnArgs {
    std::string insert;   // an insert id, or kFinisherAllInserts
    bool has_range = false;
    double start_s = 0.0;
    double end_s = 0.0;
    bool revert = false;   // restore the last Learn's before values
};

struct FinisherParamChange {
    std::string insert;
    std::string param;   // a learn_* id
    float before = 0.0f;
    float after = 0.0f;
};

struct FinisherLearnResult {
    std::vector<FinisherParamChange> changes;   // one atomic write
    uint32_t skipped_classic = 0;
};

// The engine side, so the command handler and the agent tools take a fake.
class FinisherControl {
public:
    virtual ~FinisherControl() = default;
    // False, `why` set, for an unknown insert or one that is not a Finisher.
    virtual bool status(const std::string& insert, FinisherStatus& out, std::string& why) = 0;
    // False, `why` set, when nothing was changed; true = one atomic write,
    // whose before/after values are in `out`.
    virtual bool learn(const FinisherLearnArgs& args, FinisherLearnResult& out, std::string& why) = 0;
};

namespace finisher_wire_detail {

inline const char* engine_word(FinisherEngine e) { return e == FinisherEngine::Modern ? "modern" : "classic"; }

inline const char* learn_word(FinisherLearnState s) {
    return s == FinisherLearnState::Running   ? "running"
           : s == FinisherLearnState::Applied ? "applied"
           : s == FinisherLearnState::Failed  ? "failed"
                                              : "idle";
}

inline bool plain_word(const std::string& w) {
    if (w.empty() || w == "-") return false;
    for (const char c : w) {
        if (c == '=' || c == ',' || static_cast<unsigned char>(c) <= ' ') return false;
    }
    return true;
}

inline bool number(const std::string& v, double& out) {
    if (v.empty()) return false;
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return end != nullptr && *end == '\0' && std::isfinite(out);
}

inline bool count(const std::string& v, uint32_t& out) {
    double d = 0.0;
    if (!number(v, d) || d < 0.0 || d > 4294967295.0 || std::floor(d) != d) return false;
    out = static_cast<uint32_t>(d);
    return true;
}

inline std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.9g", v);   // a float reads back bit for bit
    return b;
}

// Splits "k=v k=v" into pairs; false on a word without '=' or a repeated key.
inline bool pairs(const std::string& text, std::vector<std::pair<std::string, std::string>>& out,
                  std::string& why) {
    out.clear();
    std::size_t at = 0;
    while (at < text.size()) {
        if (text[at] == ' ') {
            ++at;
            continue;
        }
        const std::size_t stop = text.find(' ', at);
        const std::string word = text.substr(at, stop == std::string::npos ? std::string::npos : stop - at);
        at = stop == std::string::npos ? text.size() : stop;
        const std::size_t eq = word.find('=');
        if (eq == std::string::npos || eq == 0) {
            why = "\"" + word + "\" is not a key=value word";
            return false;
        }
        const std::string key = word.substr(0, eq);
        for (const auto& p : out) {
            if (p.first == key) {
                why = key + " is given twice";
                return false;
            }
        }
        out.emplace_back(key, word.substr(eq + 1));
    }
    return true;
}

inline const std::string* find(const std::vector<std::pair<std::string, std::string>>& kv, const char* key) {
    for (const auto& p : kv) {
        if (p.first == key) return &p.second;
    }
    return nullptr;
}

// False, `why` naming it, when a key is not one of `allowed`.
inline bool only(const std::vector<std::pair<std::string, std::string>>& kv,
                 std::initializer_list<const char*> allowed, std::string& why) {
    for (const auto& p : kv) {
        bool ok = false;
        for (const char* a : allowed) ok = ok || p.first == a;
        if (!ok) {
            why = "\"" + p.first + "\" is not a finisher word";
            return false;
        }
    }
    return true;
}

inline bool flag(const std::string& v, bool& out) {
    if (v != "0" && v != "1") return false;
    out = v == "1";
    return true;
}

}  // namespace finisher_wire_detail

inline std::string format_finisher_status_argument(const std::string& insert) { return "insert=" + insert; }

inline bool parse_finisher_status_argument(const std::string& text, std::string& insert, std::string& why) {
    using namespace finisher_wire_detail;
    std::vector<std::pair<std::string, std::string>> kv;
    if (!pairs(text, kv, why) || !only(kv, {"insert"}, why)) return false;
    const std::string* v = find(kv, "insert");
    if (v == nullptr || !plain_word(*v) || *v == kFinisherAllInserts) {
        why = "insert= names one insert id";
        return false;
    }
    insert = *v;
    return true;
}

inline std::string format_finisher_learn_argument(const FinisherLearnArgs& a) {
    using finisher_wire_detail::num;
    std::string s = "insert=" + a.insert;
    if (a.has_range) s += " start_s=" + num(a.start_s) + " end_s=" + num(a.end_s);
    if (a.revert) s += " revert=1";
    return s;
}

inline bool parse_finisher_learn_argument(const std::string& text, FinisherLearnArgs& out, std::string& why) {
    using namespace finisher_wire_detail;
    out = FinisherLearnArgs{};
    std::vector<std::pair<std::string, std::string>> kv;
    if (!pairs(text, kv, why) || !only(kv, {"insert", "start_s", "end_s", "revert"}, why)) return false;
    const std::string* ins = find(kv, "insert");
    if (ins == nullptr || !plain_word(*ins)) {
        why = "insert= names an insert id or all";
        return false;
    }
    out.insert = *ins;
    if (const std::string* r = find(kv, "revert")) {
        if (*r != "1") {
            why = "revert=1 is the only revert word";
            return false;
        }
        out.revert = true;
    }
    const std::string* a = find(kv, "start_s");
    const std::string* b = find(kv, "end_s");
    if ((a == nullptr) != (b == nullptr)) {
        why = "start_s and end_s come together";
        return false;
    }
    if (a != nullptr) {
        out.has_range = true;
        if (!number(*a, out.start_s) || !number(*b, out.end_s) || out.start_s < 0.0 ||
            out.end_s <= out.start_s) {
            why = "the range needs 0 <= start_s < end_s";
            return false;
        }
        if (out.revert) {
            why = "revert restores the last Learn; it takes no range";
            return false;
        }
    }
    return true;
}

// "changes=2 skipped_classic=1" then one line per parameter:
// "change insert=ins:1 param=learn_gain_db before=0 after=-3".
inline std::string format_finisher_learn_result(const FinisherLearnResult& r) {
    using finisher_wire_detail::num;
    std::string t = "changes=" + num(static_cast<double>(r.changes.size())) +
                    " skipped_classic=" + num(r.skipped_classic);
    for (const FinisherParamChange& c : r.changes) {
        t += "\nchange insert=" + c.insert + " param=" + c.param + " before=" + num(c.before) +
             " after=" + num(c.after);
    }
    return t;
}

inline bool parse_finisher_learn_result(const std::string& text, FinisherLearnResult& out, std::string& why) {
    using namespace finisher_wire_detail;
    out = FinisherLearnResult{};
    std::size_t at = text.find('\n');
    std::vector<std::pair<std::string, std::string>> kv;
    uint32_t n = 0;
    if (!pairs(text.substr(0, at), kv, why) || !only(kv, {"changes", "skipped_classic"}, why) ||
        find(kv, "changes") == nullptr || find(kv, "skipped_classic") == nullptr ||
        !count(*find(kv, "changes"), n) || !count(*find(kv, "skipped_classic"), out.skipped_classic)) {
        if (why.empty()) why = "not a learn result";
        return false;
    }
    while (at != std::string::npos) {
        const std::size_t from = at + 1;
        at = text.find('\n', from);
        const std::string line = text.substr(from, at == std::string::npos ? std::string::npos : at - from);
        FinisherParamChange c;
        double b = 0.0, a = 0.0;
        const bool ok = line.compare(0, 7, "change ") == 0 && pairs(line.substr(7), kv, why) &&
                        only(kv, {"insert", "param", "before", "after"}, why) && find(kv, "insert") &&
                        find(kv, "param") && find(kv, "before") && find(kv, "after") &&
                        plain_word(*find(kv, "insert")) && plain_word(*find(kv, "param")) &&
                        number(*find(kv, "before"), b) && number(*find(kv, "after"), a);
        if (!ok) {
            why = "not a change line: " + line;
            return false;
        }
        c.insert = *find(kv, "insert");
        c.param = *find(kv, "param");
        c.before = static_cast<float>(b);
        c.after = static_cast<float>(a);
        out.changes.push_back(std::move(c));
    }
    if (out.changes.size() != n) {
        why = "changes= does not count the change lines";
        return false;
    }
    return true;
}

// "engine=modern role=bass learn=idle latency=64 paths=2" then one line
// per path: "path id=sub peak_db=-12.5 rms_db=-20 eco=0 gated=0 latency=64".
inline std::string format_finisher_status(const FinisherStatus& s) {
    using namespace finisher_wire_detail;
    std::string t = std::string("engine=") + engine_word(s.engine) + " role=" + (s.role.empty() ? "-" : s.role) +
                    " learn=" + learn_word(s.learn) + " latency=" + num(s.total_latency_samples) +
                    " paths=" + num(static_cast<double>(s.paths.size()));
    for (const FinisherPathStatus& p : s.paths) {
        t += "\npath id=" + p.id + " peak_db=" + num(p.peak_db) + " rms_db=" + num(p.rms_db) +
             " eco=" + (p.eco ? "1" : "0") + " gated=" + (p.gated_off ? "1" : "0") +
             " latency=" + num(p.latency_samples);
    }
    return t;
}

inline bool parse_finisher_status(const std::string& text, FinisherStatus& out, std::string& why) {
    using namespace finisher_wire_detail;
    out = FinisherStatus{};
    std::vector<std::string> lines;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t nl = text.find('\n', at);
        lines.push_back(text.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
        if (nl == std::string::npos) break;
        at = nl + 1;
    }
    std::vector<std::pair<std::string, std::string>> kv;
    if (!pairs(lines[0], kv, why) || !only(kv, {"engine", "role", "learn", "latency", "paths"}, why)) return false;
    const std::string* engine = find(kv, "engine");
    const std::string* role = find(kv, "role");
    const std::string* learn = find(kv, "learn");
    const std::string* latency = find(kv, "latency");
    const std::string* paths = find(kv, "paths");
    uint32_t n = 0;
    if (engine == nullptr || role == nullptr || learn == nullptr || latency == nullptr || paths == nullptr ||
        (*engine != "classic" && *engine != "modern") || !count(*latency, out.total_latency_samples) ||
        !count(*paths, n) || n > kFinisherMaxPaths || n + 1 != lines.size()) {
        why = "not a finisher status: " + lines[0];
        return false;
    }
    out.engine = *engine == "modern" ? FinisherEngine::Modern : FinisherEngine::Classic;
    if (out.engine == FinisherEngine::Classic && n != 0) {
        why = "a Classic Finisher has no paths";
        return false;
    }
    if (*role != "-") {
        if (!plain_word(*role)) {
            why = "role is not a word";
            return false;
        }
        out.role = *role;
    }
    bool known = false;
    for (FinisherLearnState st : {FinisherLearnState::Idle, FinisherLearnState::Running,
                                  FinisherLearnState::Applied, FinisherLearnState::Failed}) {
        if (*learn == learn_word(st)) {
            out.learn = st;
            known = true;
        }
    }
    if (!known) {
        why = "learn=" + *learn + " is not a Learn state";
        return false;
    }
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.compare(0, 5, "path ") != 0 || !pairs(line.substr(5), kv, why) ||
            !only(kv, {"id", "peak_db", "rms_db", "eco", "gated", "latency"}, why)) {
            if (why.empty()) why = "not a path line: " + line;
            return false;
        }
        FinisherPathStatus p;
        const std::string* id = find(kv, "id");
        const std::string* pk = find(kv, "peak_db");
        const std::string* rms = find(kv, "rms_db");
        const std::string* eco = find(kv, "eco");
        const std::string* gated = find(kv, "gated");
        const std::string* lat = find(kv, "latency");
        double pkv = 0.0, rmsv = 0.0;
        if (id == nullptr || pk == nullptr || rms == nullptr || eco == nullptr || gated == nullptr ||
            lat == nullptr || !plain_word(*id) || !number(*pk, pkv) || !number(*rms, rmsv) ||
            !flag(*eco, p.eco) || !flag(*gated, p.gated_off) || !count(*lat, p.latency_samples)) {
            why = "not a path line: " + line;
            return false;
        }
        p.id = *id;
        p.peak_db = static_cast<float>(pkv);
        p.rms_db = static_cast<float>(rmsv);
        out.paths.push_back(std::move(p));
    }
    return true;
}

}  // namespace sonora::api

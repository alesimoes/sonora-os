// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's arguments and replies (ADR-0307, protocol 106). Its
// own file so wire.cpp does not grow: they ride CommandRequest::argument
// and CommandReply::message, which wire.cpp already carries.
#include "sonora/api/mix_assist.h"

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api {

namespace {

constexpr const char* kScopeNames[] = {"gain", "buses", "parallel", "space", "all"};
constexpr const char* kWhich = "which=";

std::string escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '\t': out += "\\t"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\0': out += "\\0"; break;
        default: out += c;
        }
    }
    return out;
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

// Decimal digits only, by hand: no sign, no locale, at most 19 digits.
bool parse_u64(const std::string& s, uint64_t& out) {
    if (s.empty() || s.size() > 19) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    out = v;
    return true;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = s.find(sep, start);
        parts.push_back(s.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos) return parts;
        start = at + 1;
    }
}

// Lines and their unescaped fields; false on a bad escape. A final line
// feed ends the last line rather than opening an empty one.
bool fields_of(const std::string& text, std::vector<std::vector<std::string>>& lines,
               std::string& why) {
    lines.clear();
    if (text.empty()) return true;
    std::vector<std::string> raw = split(text, '\n');
    if (raw.back().empty()) raw.pop_back();
    for (const std::string& line : raw) {
        std::vector<std::string> fields = split(line, '\t');
        for (std::string& f : fields) {
            std::string plain;
            if (!unescape(f, plain)) {
                why = "a mix plan field with a bad escape";
                return false;
            }
            f = std::move(plain);
        }
        lines.push_back(std::move(fields));
    }
    return true;
}

bool read_revision(const std::vector<std::vector<std::string>>& lines, uint64_t& out,
                   std::string& why) {
    if (lines.empty() || lines[0].size() != 2 || lines[0][0] != "revision" ||
        !parse_u64(lines[0][1], out)) {
        why = "a mix plan without its revision line";
        return false;
    }
    return true;
}

}  // namespace

const char* mix_plan_scope_name(MixPlanScope scope) {
    const auto i = static_cast<uint32_t>(scope);
    return i <= static_cast<uint32_t>(MixPlanScope::All) ? kScopeNames[i] : "";
}

std::string encode_mix_plan_scope(MixPlanScope scope) {
    return std::string(kWhich) + mix_plan_scope_name(scope);
}

bool decode_mix_plan_scope(const std::string& text, MixPlanScope& out, std::string& why) {
    const std::string which = kWhich;
    if (text.compare(0, which.size(), which) == 0) {
        const std::string name = text.substr(which.size());
        for (uint32_t i = 0; i <= static_cast<uint32_t>(MixPlanScope::All); ++i) {
            if (name == kScopeNames[i]) {
                out = static_cast<MixPlanScope>(i);
                return true;
            }
        }
    }
    why = "a mix plan scope other than which=gain|buses|parallel|space|all";
    return false;
}

bool is_refx_style_id(const std::string& id) {
    const std::string prefix = kRefxStylePrefix;
    if (id.compare(0, prefix.size(), prefix) != 0) return false;
    const std::string tag = id.substr(prefix.size());
    return !tag.empty() && tag.size() <= kMaxRefxStyleTag &&
           tag.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos;
}

bool is_space_style_id(const std::string& id) {
    if (is_refx_style_id(id)) return true;
    return !id.empty() && id.size() <= 32 &&
           id.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == std::string::npos;
}

std::string encode_mix_plan_request(MixPlanScope scope, const std::string& style) {
    std::string out = encode_mix_plan_scope(scope);
    if (!style.empty()) out += ";style=" + style;
    return out;
}

bool decode_mix_plan_request(const std::string& text, MixPlanScope& scope, std::string& style,
                             std::string& why) {
    static const std::string kStyle = ";style=";
    const std::size_t at = text.find(kStyle);
    if (!decode_mix_plan_scope(text.substr(0, at), scope, why)) return false;
    style.clear();
    if (at == std::string::npos) return true;
    const std::string id = text.substr(at + kStyle.size());
    if (!is_space_style_id(id)) {
        why = "a space style other than an id of lower-case letters and '_', or refx:<tag>";
        return false;
    }
    // Only the planners that build space read a style; elsewhere it would be
    // silently ignored, so it is refused.
    if (scope != MixPlanScope::Space && scope != MixPlanScope::All) {
        why = "a space style only goes with which=space or which=all";
        return false;
    }
    style = id;
    return true;
}

std::string encode_mix_plan_reply(const MixPlanReply& reply) {
    std::string out = "revision\t" + std::to_string(reply.base_revision) + "\n";
    for (const MixPlanStep& s : reply.steps) {
        out += "step\t" + escape(s.id) + "\t" + escape(s.title) + "\t" + escape(s.reason) + "\n";
        for (const std::string& m : s.members) out += "member\t" + escape(m) + "\n";
        for (const std::string& n : s.notes) out += "note\t" + escape(n) + "\n";
    }
    for (const std::string& d : reply.diff) out += "diff\t" + escape(d) + "\n";
    return out;
}

bool decode_mix_plan_reply(const std::string& text, MixPlanReply& out, std::string& why) {
    std::vector<std::vector<std::string>> lines;
    MixPlanReply r;
    if (!fields_of(text, lines, why) || !read_revision(lines, r.base_revision, why)) return false;
    std::set<std::string> ids;
    std::size_t members = 0;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string>& f = lines[i];
        const bool diff_started = !r.diff.empty();
        if (f[0] == "step" && f.size() == 4 && !diff_started) {
            if (f[1].empty() || !ids.insert(f[1]).second) {
                why = "a mix plan step with an empty or repeated id";
                return false;
            }
            if (r.steps.size() == kMaxMixPlanSteps) {
                why = "a mix plan with more steps than " + std::to_string(kMaxMixPlanSteps);
                return false;
            }
            r.steps.push_back(MixPlanStep{f[1], f[2], f[3], {}, {}});
        } else if (f[0] == "member" && f.size() == 2 && !diff_started) {
            if (r.steps.empty() || f[1].empty() || !r.steps.back().notes.empty()) {
                why = "a mix plan member that is empty, outside a step or after its notes";
                return false;
            }
            if (++members > kMaxMixPlanMembers) {
                why = "a mix plan with more members than " + std::to_string(kMaxMixPlanMembers);
                return false;
            }
            r.steps.back().members.push_back(f[1]);
        } else if (f[0] == "note" && f.size() == 2 && !diff_started) {
            if (r.steps.empty() || f[1].empty()) {
                why = "a mix plan note that is empty or outside a step";
                return false;
            }
            if (r.steps.back().notes.size() == kMaxMixPlanStepNotes) {
                why = "a mix plan step with more notes than " +
                      std::to_string(kMaxMixPlanStepNotes);
                return false;
            }
            r.steps.back().notes.push_back(f[1]);
        } else if (f[0] == "diff" && f.size() == 2) {
            if (r.diff.size() == kMaxMixPlanDiffLines) {
                why = "a mix plan diff past its limit";
                return false;
            }
            r.diff.push_back(f[1]);
        } else {
            why = "a mix plan line this version does not write: " + f[0];
            return false;
        }
    }
    for (const MixPlanStep& s : r.steps) {
        if (s.members.empty()) {
            why = "a mix plan step with no member";
            return false;
        }
    }
    out = std::move(r);
    return true;
}

std::string encode_mix_plan_apply(const MixPlanApply& apply) {
    std::string out = "revision\t" + std::to_string(apply.base_revision) + "\n";
    for (const std::string& m : apply.members) out += "member\t" + escape(m) + "\n";
    return out;
}

bool decode_mix_plan_apply(const std::string& text, MixPlanApply& out, std::string& why) {
    std::vector<std::vector<std::string>> lines;
    MixPlanApply a;
    if (!fields_of(text, lines, why) || !read_revision(lines, a.base_revision, why)) return false;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string>& f = lines[i];
        if (f[0] != "member" || f.size() != 2 || f[1].empty()) {
            why = "a mix plan apply line this version does not write";
            return false;
        }
        if (a.members.size() == kMaxMixPlanMembers) {
            why = "a mix plan apply with more members than " +
                  std::to_string(kMaxMixPlanMembers);
            return false;
        }
        a.members.push_back(f[1]);
    }
    if (a.members.empty()) {
        why = "a mix plan apply with no member";
        return false;
    }
    out = std::move(a);
    return true;
}

}  // namespace sonora::api

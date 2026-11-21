// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session's line text ("key<tab>value", ADR-0307's escapes),
// shared by agent_control_wire.cpp and agent_command_wire.cpp. Internal to
// sonora_api: not a public header.
#pragma once

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/agent_control.h"

namespace sonora::api::agent_text {

using Fields = std::vector<std::pair<std::string, std::string>>;

inline std::string escape(const std::string& s) {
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

inline bool unescape(const std::string& s, std::string& out) {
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

inline std::string join(const Fields& f) {
    std::string s;
    for (const auto& kv : f) {
        if (!s.empty()) s += '\n';
        s += kv.first + '\t' + escape(kv.second);
    }
    return s;
}

inline bool split(const std::string& text, Fields& out, std::string& why) {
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

inline std::string real_text(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

inline bool word(const std::string& v, const char* a, const char* b, const char* c,
                 uint32_t& out) {
    const char* names[] = {a, b, c};
    for (uint32_t i = 0; i < 3; ++i) {
        if (names[i] != nullptr && v == names[i]) {
            out = i;
            return true;
        }
    }
    return false;
}

}  // namespace sonora::api::agent_text

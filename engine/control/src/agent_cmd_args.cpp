// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_cmd_args.h"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "sonora/api/agent_control.h"

namespace sonora {

namespace {

const char* const kKeys[] = {"tracks", "regions", "from",  "to",       "at",    "db",
                             "colour", "param",   "count", "channels", "group", "folder",
                             "vca",    "ramp_in", "ramp_out", "length", "hz",
                             "name"};

bool known(const std::string& key) {
    for (const char* k : kKeys) {
        if (key == k) return true;
    }
    return false;
}

std::string refusal(const std::string& what) {
    return std::string(api::kAgentPolicy) + ": " + what;
}

bool whole(const std::string& s, uint64_t& out) {
    if (s.empty() || s.size() > 19) return false;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
    }
    out = std::strtoull(s.c_str(), nullptr, 10);
    return true;
}

}  // namespace

bool AgentCmdArgs::parse(const std::string& text, std::string& why) {
    fields_.clear();
    std::size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() && text[at] == ' ') ++at;
        if (at >= text.size()) break;
        const std::size_t eq = text.find('=', at);
        const std::size_t space = text.find(' ', at);
        if (eq == std::string::npos || (space != std::string::npos && space < eq)) {
            why = refusal("\"" + text.substr(at, space - at) + "\" is not key=value");
            return false;
        }
        const std::string key = text.substr(at, eq - at);
        if (!known(key)) {
            why = refusal("no argument key \"" + key + "\"");
            return false;
        }
        if (fields_.count(key) != 0) {
            why = refusal(key + " given twice");
            return false;
        }
        // The name is free text: it takes the rest of the line.
        const std::size_t end =
            key == "name" ? text.size() : (space == std::string::npos ? text.size() : space);
        fields_[key] = text.substr(eq + 1, end - eq - 1);
        at = end;
    }
    return true;
}

std::string AgentCmdArgs::text(const char* key) const {
    const auto it = fields_.find(key);
    return it == fields_.end() ? std::string() : it->second;
}

bool AgentCmdArgs::ids(const char* key, const char* prefix, std::vector<model::Id>& out,
                       std::string& why) const {
    out.clear();
    const std::string list = text(key);
    const std::string p = prefix;
    std::size_t at = 0;
    while (at <= list.size()) {
        const std::size_t comma = list.find(',', at);
        std::string item = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        if (item.compare(0, p.size(), p) == 0) {
            item.erase(0, p.size());
        } else if (p == "rgn:" && item.compare(0, 4, "reg:") == 0) {
            item.erase(0, 4);   // the read tools' earlier form of the same id
        }
        uint64_t v = 0;
        if (!whole(item, v) || v == 0) {
            why = refusal(std::string(key) + " takes ids like " + p + "12, comma-separated");
            return false;
        }
        out.push_back(static_cast<model::Id>(v));
        if (comma == std::string::npos) break;
        at = comma + 1;
    }
    return true;
}

bool AgentCmdArgs::id(const char* key, const char* prefix, model::Id& out, std::string& why) const {
    std::vector<model::Id> got;
    if (!ids(key, prefix, got, why)) return false;
    if (got.size() != 1) {
        why = refusal(std::string(key) + " takes one id");
        return false;
    }
    out = got[0];
    return true;
}

bool AgentCmdArgs::frames(const char* key, model::Frames& out, std::string& why) const {
    uint64_t v = 0;
    if (!whole(text(key), v) || v > static_cast<uint64_t>(INT64_MAX / 2)) {
        why = refusal(std::string(key) + " takes a frame, a whole number from 0");
        return false;
    }
    out = static_cast<model::Frames>(v);
    return true;
}

bool AgentCmdArgs::number(const char* key, double& out, std::string& why) const {
    const std::string s = text(key);
    char* end = nullptr;
    errno = 0;
    const double v = s.empty() ? 0.0 : std::strtod(s.c_str(), &end);
    if (s.empty() || end == nullptr || *end != '\0' || errno != 0 || !std::isfinite(v)) {
        why = refusal(std::string(key) + " takes a number");
        return false;
    }
    out = v;
    return true;
}

}  // namespace sonora

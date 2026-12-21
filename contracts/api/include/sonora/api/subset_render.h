// SPDX-License-Identifier: GPL-3.0-or-later
//
// The subset render on the wire (plan finisher.role_rack §11b, G1): the
// ssp/1 tools render.subset and render.solo run this one command through
// agent.command (kAgentCommandTools). No protocol bump: the command is new
// and an engine without it answers "no such command".
//
//   Command  "mix.render_subset"  argument: format_subset_render_argument()
//   Event    EventKind::Bounce, exactly as mix.bounce's (api/bounce.h): the
//            render is an offline bounce of a copy of the mix, so its
//            progress and its end (the file's relative path once Done) are
//            the bounce's events.
//
// The argument is space-separated key=value words, every key once:
//   "strips=trk:<id>[,bus:<id>...] start_s=<s> end_s=<s>
//    sends=include|private|exclude name=<file name>"
// sends: include keeps every send of the selected tracks; private only
// those to a bus nothing else feeds (render.solo without include_room);
// exclude none. name is the file's name in "Bounced Files" without a
// folder or an extension, one word. The file is a float32 WAV at the
// session's rate. What a strip selects is engine/control's subset_render.h.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCommandRenderSubset = "mix.render_subset";

enum class SubsetRenderSends { Include, Private, Exclude };

struct SubsetRenderArgs {
    std::vector<std::string> strips;
    double start_s = 0.0;
    double end_s = 0.0;
    SubsetRenderSends sends = SubsetRenderSends::Include;
    std::string name;
};

inline const char* subset_render_sends_word(SubsetRenderSends s) {
    return s == SubsetRenderSends::Private   ? "private"
           : s == SubsetRenderSends::Exclude ? "exclude"
                                             : "include";
}

inline std::string format_subset_render_argument(const SubsetRenderArgs& a) {
    std::string s = "strips=";
    for (std::size_t i = 0; i < a.strips.size(); ++i) s += (i ? "," : "") + a.strips[i];
    char num[64];
    // %.17g: the seconds read back as the same double.
    std::snprintf(num, sizeof num, "%.17g", a.start_s);
    s += std::string(" start_s=") + num;
    std::snprintf(num, sizeof num, "%.17g", a.end_s);
    s += std::string(" end_s=") + num;
    s += std::string(" sends=") + subset_render_sends_word(a.sends);
    s += " name=" + a.name;
    return s;
}

namespace subset_render_detail {

inline bool plain_word(const std::string& w) {
    if (w.empty()) return false;
    for (const char c : w) {
        if (c == '/' || c == '\\' || c == ',' || c == '=' || static_cast<unsigned char>(c) <= ' ') {
            return false;
        }
    }
    return w != "." && w != "..";
}

inline bool seconds(const std::string& v, double& out) {
    if (v.empty()) return false;
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return end != nullptr && *end == '\0' && std::isfinite(out);
}

}  // namespace subset_render_detail

// False, `why` naming the word, for an unknown, repeated or missing key, a
// malformed value, or an empty range.
inline bool parse_subset_render_argument(const std::string& text, SubsetRenderArgs& out,
                                         std::string& why) {
    using namespace subset_render_detail;
    out = SubsetRenderArgs{};
    bool seen[5] = {false, false, false, false, false};
    static const char* const kKeys[5] = {"strips", "start_s", "end_s", "sends", "name"};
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
        const std::string key = eq == std::string::npos ? word : word.substr(0, eq);
        const std::string value = eq == std::string::npos ? std::string() : word.substr(eq + 1);
        int k = -1;
        for (int i = 0; i < 5; ++i) {
            if (key == kKeys[i]) k = i;
        }
        if (k < 0 || eq == std::string::npos) {
            why = "\"" + word + "\" is not a subset render word";
            return false;
        }
        if (seen[k]) {
            why = key + " is given twice";
            return false;
        }
        seen[k] = true;
        bool ok = true;
        if (k == 0) {
            std::size_t from = 0;
            while (ok && from <= value.size()) {
                const std::size_t comma = value.find(',', from);
                const std::string ref = value.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
                ok = plain_word(ref);
                if (ok) out.strips.push_back(ref);
                if (comma == std::string::npos) break;
                from = comma + 1;
            }
        } else if (k == 1) {
            ok = seconds(value, out.start_s) && out.start_s >= 0.0;
        } else if (k == 2) {
            ok = seconds(value, out.end_s);
        } else if (k == 3) {
            ok = value == "include" || value == "private" || value == "exclude";
            out.sends = value == "private"   ? SubsetRenderSends::Private
                        : value == "exclude" ? SubsetRenderSends::Exclude
                                             : SubsetRenderSends::Include;
        } else {
            ok = plain_word(value);
            out.name = value;
        }
        if (!ok) {
            why = key + "=\"" + value + "\" is not valid";
            return false;
        }
    }
    for (int i = 0; i < 5; ++i) {
        if (!seen[i]) {
            why = std::string(kKeys[i]) + " is missing";
            return false;
        }
    }
    if (out.end_s <= out.start_s) {
        why = "end_s must be after start_s";
        return false;
    }
    return true;
}

}  // namespace sonora::api

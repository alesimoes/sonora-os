// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Bounce Mix renders (ADR-0263, protocol 94): the words source= and
// each= of the mix.bounce argument (bounce.h).
//
//   source=main                      the master mix, as before (the default)
//   source=output:<id>[,<id>...]     everything going out on that output: a
//                                    bus id, or 0 for the master
//   source=tracks:<id>[,<id>...]     the named tracks
//   each=1                           one file per output or per track, in a
//                                    folder, by the mix.stems plan (stems.h)
//
// Without each=, output:<id> and tracks: give ONE file (the tracks summed);
// a list of outputs without each= is refused, and so is each= with main.
// each=1 keeps mix.stems' offline rules: no real time, no normalise.
// Capability kCapabilityBounceSource in Hello::capabilities; an engine
// without it refuses source= and each= as unknown words.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCapabilityBounceSource = "mix.bounce.source";

enum class BounceSourceKind : uint32_t { Main = 0, Output = 1, Tracks = 2 };

struct BounceSource {
    BounceSourceKind kind = BounceSourceKind::Main;
    // Output ids (0 is the master) or track ids, in the order given; empty
    // for Main.
    std::vector<uint64_t> ids;
};

inline std::string format_bounce_source(const BounceSource& s) {
    if (s.kind == BounceSourceKind::Main) return "main";
    std::string v = s.kind == BounceSourceKind::Output ? "output:" : "tracks:";
    for (std::size_t i = 0; i < s.ids.size(); ++i) {
        if (i != 0) v += ',';
        v += std::to_string(s.ids[i]);
    }
    return v;
}

// "main", "output:<ids>" or "tracks:<ids>"; refuses an empty list, a
// non-number, a repeat, and track id 0 (0 is only the master output).
inline bool parse_bounce_source(const std::string& v, BounceSource& out, std::string& why) {
    BounceSource s;
    if (v == "main") {
        out = s;
        return true;
    }
    const std::size_t colon = v.find(':');
    const std::string kind = colon == std::string::npos ? v : v.substr(0, colon);
    if (kind == "output") s.kind = BounceSourceKind::Output;
    else if (kind == "tracks") s.kind = BounceSourceKind::Tracks;
    else {
        why = "bounce source is main, output:<id> or tracks:<id>, not \"" + v + "\"";
        return false;
    }
    const std::string list = colon == std::string::npos ? std::string() : v.substr(colon + 1);
    std::size_t pos = 0;
    while (pos <= list.size()) {
        std::size_t comma = list.find(',', pos);
        if (comma == std::string::npos) comma = list.size();
        const std::string item = list.substr(pos, comma - pos);
        char* endp = nullptr;
        const unsigned long long n = std::strtoull(item.c_str(), &endp, 10);
        // 18 digits: no overflow in strtoull; ids are never that long.
        if (item.empty() || item.size() > 18 || *endp != '\0' || item[0] == '-' ||
            item[0] == '+' || (n == 0 && s.kind == BounceSourceKind::Tracks)) {
            why = "bounce source " + kind + " is a list of " +
                  (s.kind == BounceSourceKind::Output ? "output" : "track") + " ids, not \"" +
                  list + "\"";
            return false;
        }
        for (const uint64_t seen : s.ids) {
            if (seen == n) {
                why = "bounce source names " + kind + " " + item + " twice";
                return false;
            }
        }
        s.ids.push_back(n);
        pos = comma + 1;
    }
    out = s;
    return true;
}

}  // namespace sonora::api

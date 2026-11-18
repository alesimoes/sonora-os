// SPDX-License-Identifier: GPL-3.0-or-later
//
// The argument of session.consolidate (ADR-0031 §6, protocol 63), written by
// the interface and read by the engine and the fake from this one place.
//
//   "track=<id> start=<frame> end=<frame> [playlist=<id>] [name=<text>]"
//
// Ids are model ids, decimal; the range is [start, end) in frames. The name
// runs to the end of the argument, spaces and all, so it comes last. Without
// "playlist" the track's active one is consolidated.
//
// Protocol 100 (ADR-0288), with the capability "session.consolidate_batch":
//
//   "tracks=<id>[:<playlist>],<id>[:<playlist>]... start= end= [name=]"
//
// several tracks over one range, rendered by one job and committed as one
// undo step. `tracks` replaces `track` and `playlist` (giving both is
// refused); 2 to kConsolidateMaxTracks ids, none twice. The first track is
// parsed into `track`/`playlist`, the rest into `extra`, so a one-track
// caller is unchanged. An engine without the capability parses the key
// (this header is shared) but refuses any `extra` with
// kConsolidateOneTrackRefusal: it never consolidates only the first track.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api {

inline constexpr const char* kCapabilityConsolidateBatch = "session.consolidate_batch";

// The model's kMaxCompoundMembers: each track adds at least one member to
// the one Compound, so more tracks than this could never commit.
inline constexpr std::size_t kConsolidateMaxTracks = 256;

inline constexpr const char* kConsolidateOneTrackRefusal =
    "Consolidate renders one track at a time on this engine. Select one track. "
    "Nothing was consolidated.";

struct ConsolidateTrack {
    uint64_t track = 0;
    uint64_t playlist = 0;  // 0: the track's active playlist
};

struct ConsolidateArgument {
    uint64_t track = 0;
    uint64_t playlist = 0;
    int64_t start = 0;
    int64_t end = 0;
    std::string name;
    // The second track onwards of a `tracks=` request; empty for one track.
    std::vector<ConsolidateTrack> extra;
};

inline std::string format_consolidate_argument(const ConsolidateArgument& a) {
    std::string s;
    if (a.extra.empty()) {
        s = "track=" + std::to_string(a.track);
    } else {
        const auto one = [](uint64_t t, uint64_t p) {
            return std::to_string(t) + (p != 0 ? ":" + std::to_string(p) : std::string());
        };
        s = "tracks=" + one(a.track, a.playlist);
        for (const ConsolidateTrack& t : a.extra) s += "," + one(t.track, t.playlist);
    }
    s += " start=" + std::to_string(a.start) + " end=" + std::to_string(a.end);
    if (a.playlist != 0 && a.extra.empty()) s += " playlist=" + std::to_string(a.playlist);
    if (!a.name.empty()) s += " name=" + a.name;
    return s;
}

namespace detail {

inline bool parse_decimal(const std::string& text, bool allow_negative, int64_t& out) {
    std::size_t i = 0;
    bool negative = false;
    if (i < text.size() && text[i] == '-' && allow_negative) {
        negative = true;
        ++i;
    }
    if (i >= text.size() || text.size() - i > 18) return false;
    int64_t v = 0;
    for (; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        v = v * 10 + (text[i] - '0');
    }
    out = negative ? -v : v;
    return true;
}

// "<id>[:<playlist>],..." into `out`; false, with `why`, on a malformed
// entry, an id 0, an id twice, fewer than two or too many.
inline bool parse_consolidate_tracks(const std::string& value, std::vector<ConsolidateTrack>& out,
                                     std::string& why) {
    out.clear();
    std::size_t pos = 0;
    while (true) {
        std::size_t comma = value.find(',', pos);
        if (comma == std::string::npos) comma = value.size();
        const std::string entry = value.substr(pos, comma - pos);
        const std::size_t colon = entry.find(':');
        int64_t t = 0, p = 0;
        if (!parse_decimal(entry.substr(0, colon), false, t) ||
            (colon != std::string::npos && !parse_decimal(entry.substr(colon + 1), false, p))) {
            why = "session.consolidate: \"tracks=" + value + "\" is not a list of <id>[:<playlist>]";
            return false;
        }
        if (t == 0) {
            why = "session.consolidate: track 0 in tracks= is no track";
            return false;
        }
        for (const ConsolidateTrack& seen : out) {
            if (seen.track == static_cast<uint64_t>(t)) {
                why = "session.consolidate: track " + std::to_string(t) + " is in tracks= twice";
                return false;
            }
        }
        if (out.size() == kConsolidateMaxTracks) {
            why = "session.consolidate: tracks= names more than " +
                  std::to_string(kConsolidateMaxTracks) + " tracks";
            return false;
        }
        out.push_back({static_cast<uint64_t>(t), static_cast<uint64_t>(p)});
        if (comma == value.size()) break;
        pos = comma + 1;
    }
    if (out.size() < 2) {
        why = "session.consolidate: tracks= needs two tracks or more; one is track=";
        return false;
    }
    return true;
}

}  // namespace detail

// False, with `why`, for anything but the form above: a missing track,
// start or end, a key twice or unknown, a value that is not a number,
// `tracks` beside `track` or `playlist`.
inline bool parse_consolidate_argument(const std::string& text, ConsolidateArgument& out,
                                       std::string& why) {
    ConsolidateArgument a;
    bool has_track = false, has_start = false, has_end = false, has_playlist = false;
    bool has_tracks = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (text[pos] == ' ') {
            ++pos;
            continue;
        }
        const std::size_t eq = text.find('=', pos);
        if (eq == std::string::npos) {
            why = "session.consolidate: \"" + text.substr(pos) + "\" is not key=value";
            return false;
        }
        const std::string key = text.substr(pos, eq - pos);
        if (key == "name") {
            a.name = text.substr(eq + 1);
            break;
        }
        std::size_t stop = text.find(' ', eq);
        if (stop == std::string::npos) stop = text.size();
        const std::string value = text.substr(eq + 1, stop - eq - 1);
        pos = stop;
        if (key == "tracks") {
            if (has_tracks) {
                why = "session.consolidate: \"tracks\" given twice";
                return false;
            }
            has_tracks = true;
            std::vector<ConsolidateTrack> list;
            if (!detail::parse_consolidate_tracks(value, list, why)) return false;
            a.track = list[0].track;
            a.playlist = list[0].playlist;
            a.extra.assign(list.begin() + 1, list.end());
            continue;
        }
        int64_t n = 0;
        bool* seen = nullptr;
        if (key == "track") {
            seen = &has_track;
        } else if (key == "playlist") {
            seen = &has_playlist;
        } else if (key == "start") {
            seen = &has_start;
        } else if (key == "end") {
            seen = &has_end;
        } else {
            why = "session.consolidate: unknown key \"" + key + "\"";
            return false;
        }
        if (*seen) {
            why = "session.consolidate: \"" + key + "\" given twice";
            return false;
        }
        *seen = true;
        if (!detail::parse_decimal(value, key == "start" || key == "end", n)) {
            why = "session.consolidate: \"" + key + "=" + value + "\" is not a number";
            return false;
        }
        if (key == "track") a.track = static_cast<uint64_t>(n);
        if (key == "playlist") a.playlist = static_cast<uint64_t>(n);
        if (key == "start") a.start = n;
        if (key == "end") a.end = n;
    }
    if (has_tracks && (has_track || has_playlist)) {
        why = "session.consolidate: give tracks= or track= and playlist=, not both";
        return false;
    }
    if (has_tracks) has_track = true;
    if (!has_track || !has_start || !has_end) {
        why = "session.consolidate needs track=, start= and end=";
        return false;
    }
    if (a.track == 0) {
        why = "session.consolidate: track=0 is no track";
        return false;
    }
    if (a.start < 0 || a.end <= a.start) {
        why = "the range to consolidate is empty";
        return false;
    }
    out = std::move(a);
    return true;
}

}  // namespace sonora::api

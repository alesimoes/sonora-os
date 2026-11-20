// SPDX-License-Identifier: GPL-3.0-or-later
//
// The MissingMedia event's text (ADR-0301, protocol 104). Its own file so
// wire.cpp does not grow; wire.cpp only asks missing_media_event_problem().
#include "sonora/api/missing_media.h"

#include <cstdint>
#include <string>
#include <utility>

#include "sonora/api/wire.h"

namespace sonora::api {

namespace {

// A tab is a field separator, but the path is the last field and may hold
// one; a line break never fits either.
bool has_control_byte(const std::string& s, bool tab_allowed) {
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (tab_allowed && c == '\t') continue;
        if (u < 0x20 || u == 0x7F) return true;
    }
    return false;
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

std::string source_problem(const MissingSource& s) {
    if (s.source_id == 0) return "a missing source with id 0";
    if (s.path.empty()) return "a missing source with no path";
    if (s.path.front() == '/') return "a missing source with an absolute path";
    if (s.path.size() > kMissingMediaMaxPath) return "a missing source path past its limit";
    if (s.reason.size() > kMissingMediaMaxReason) return "a missing source reason past its limit";
    if (has_control_byte(s.path, true) || has_control_byte(s.reason, false)) {
        return "a missing source with a control byte";
    }
    return {};
}

std::string line_of(const MissingSource& s) {
    return std::to_string(s.source_id) + '\t' + std::to_string(s.clips) + '\t' + s.reason +
           '\t' + s.path + '\n';
}

bool parse_line(const std::string& line, MissingSource& out, std::string& why) {
    std::size_t at = 0;
    std::string field[3];
    for (std::string& f : field) {
        const std::size_t tab = line.find('\t', at);
        if (tab == std::string::npos) {
            why = "a missing source line with a field missing";
            return false;
        }
        f = line.substr(at, tab - at);
        at = tab + 1;
    }
    uint64_t clips = 0;
    if (!parse_u64(field[0], out.source_id) || !parse_u64(field[1], clips) ||
        clips > UINT32_MAX) {
        why = "a missing source line whose numbers do not parse";
        return false;
    }
    out.clips = static_cast<uint32_t>(clips);
    out.reason = field[2];
    out.path = line.substr(at);
    why = source_problem(out);
    return why.empty();
}

}  // namespace

std::string encode_missing_media(const MissingMedia& m) {
    std::string text;
    for (const MissingSource& s : m.sources) {
        const std::string line = line_of(s);
        if (text.size() + line.size() > wire::kMaxText) break;
        text += line;
    }
    return text;
}

bool decode_missing_media(const std::string& text, MissingMedia& out, std::string& why) {
    MissingMedia m;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t eol = text.find('\n', at);
        if (eol == std::string::npos) {
            why = "a missing media text that does not end its last line";
            return false;
        }
        MissingSource s;
        if (!parse_line(text.substr(at, eol - at), s, why)) return false;
        if (!m.sources.empty() && s.source_id <= m.sources.back().source_id) {
            why = "missing sources out of order or listed twice";
            return false;
        }
        m.sources.push_back(std::move(s));
        at = eol + 1;
    }
    m.total = m.sources.size();
    out = std::move(m);
    why.clear();
    return true;
}

std::string missing_media_relink_recording() {
    return "stop recording before relinking a file";
}

EngineEvent to_event(const MissingMedia& m) {
    EngineEvent e;
    e.kind = EventKind::MissingMedia;
    e.text = encode_missing_media(m);
    e.frame = m.total > m.sources.size() ? m.total : m.sources.size();
    return e;
}

std::string missing_media_event_problem(const EngineEvent& e) {
    if (e.flags != 0) return "a missing media event with flags " + std::to_string(e.flags);
    MissingMedia m;
    std::string why;
    if (!decode_missing_media(e.text, m, why)) return why;
    if (e.frame < m.sources.size()) return "a missing media event counting fewer than it lists";
    return {};
}

bool from_event(const EngineEvent& e, MissingMedia& out, std::string& why) {
    if (e.kind != EventKind::MissingMedia) {
        why = "not a missing media event";
        return false;
    }
    why = missing_media_event_problem(e);
    if (!why.empty()) return false;
    std::string ignored;
    decode_missing_media(e.text, out, ignored);
    out.total = e.frame;
    return true;
}

}  // namespace sonora::api

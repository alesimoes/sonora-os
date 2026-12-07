// SPDX-License-Identifier: GPL-3.0-or-later
//
// The line reader shared by the remove-unused-audio texts (ADR-0358).
#include "unused_media_text.h"

#include "sonora/api/unused_media.h"

namespace sonora::api::unused_text {

bool parse_u64(std::string_view s, uint64_t& out) {
    if (s.empty() || s.size() > 20) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        const auto d = static_cast<uint64_t>(c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    out = v;
    return true;
}

bool has_control(std::string_view s, bool tab_ok) {
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if ((u < 0x20 && !(tab_ok && c == '\t')) || u == 0x7f) return true;
    }
    return false;
}

bool for_each_line(std::string_view text, const char* format, std::string& why, const LineFn& fn) {
    if (text.size() > kMaxUnusedMediaTextBytes) {
        why = std::string(format) + " text is over its size cap";
        return false;
    }
    bool first = true;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t nl = text.find('\n', at);
        if (nl == std::string_view::npos) {
            why = std::string(format) + " text does not end in a newline";
            return false;
        }
        const std::string_view line = text.substr(at, nl - at);
        at = nl + 1;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            why = std::string(format) + " has a line without '='";
            return false;
        }
        const std::string_view key = line.substr(0, eq);
        const std::string_view value = line.substr(eq + 1);
        if (has_control(key, false) || has_control(value, true)) {
            why = std::string(format) + " has a control byte";
            return false;
        }
        if (first) {
            uint64_t n = 0;
            if (key != format || !parse_u64(value, n) || n == 0) break;
            first = false;
            continue;
        }
        if (!fn(key, value)) return false;
    }
    if (first) {
        why = std::string("not a ") + format + " text";
        return false;
    }
    return true;
}

bool once(bool& seen, std::string_view key, const char* format, std::string& why) {
    if (!seen) return seen = true;
    why = std::string(format) + " has " + std::string(key) + " twice";
    return false;
}

std::vector<std::string_view> split_tabs(std::string_view s, std::size_t fields) {
    std::vector<std::string_view> out;
    while (out.size() + 1 < fields) {
        const std::size_t tab = s.find('\t');
        if (tab == std::string_view::npos) return {};
        out.push_back(s.substr(0, tab));
        s = s.substr(tab + 1);
    }
    out.push_back(s);
    return out;
}

std::string header(const char* format) {
    return std::string(format) + "=" + std::to_string(kUnusedMediaFormat) + "\n";
}

}  // namespace sonora::api::unused_text

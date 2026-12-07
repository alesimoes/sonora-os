// SPDX-License-Identifier: GPL-3.0-or-later
//
// The unused-audio report, its pages and the remove (ADR-0358, protocol
// 121). The trash's texts are in unused_media_trash_wire.cpp.
#include <set>

#include "sonora/api/unused_media.h"
#include "unused_media_text.h"

namespace sonora::api {

using namespace unused_text;

namespace {

constexpr const char* kPageKey = "unused.page";
constexpr const char* kPageRequestKey = "unused.page_request";
constexpr const char* kRemoveKey = "unused.remove";

constexpr const char* kKindNames[] = {"take", "import", "render", "sidecar"};
constexpr const char* kRefusalNames[] = {
    "none",          "stale_token",      "recording",  "busy",       "unparsable_session",
    "bad_argument",  "no_such_batch",    "restore_conflict", "trash_full", "io_error"};
static_assert(sizeof(kRefusalNames) / sizeof(kRefusalNames[0]) == kUnusedMediaRefusalCount,
              "a name per refusal");

bool parse_kind(std::string_view s, UnusedMediaKind& out) {
    for (uint32_t i = 0; i < 4; ++i)
        if (s == kKindNames[i]) {
            out = static_cast<UnusedMediaKind>(i);
            return true;
        }
    return false;
}

std::string path_refusal(std::string_view path) {
    if (is_session_relative_path(path)) return {};
    return "\"" + std::string(path) + "\" is not a path inside the session folder";
}

std::string entry_line(const UnusedMediaEntry& e) {
    return std::string("entry=") + unused_media_kind_name(e.kind) + "\t" +
           std::to_string(e.bytes) + "\t" + std::to_string(e.last_modified_ms) + "\t" + e.path +
           "\n";
}

bool parse_entry(std::string_view v, UnusedMediaEntry& e) {
    const auto f = split_tabs(v, 4);
    if (f.size() != 4 || !parse_kind(f[0], e.kind) || !parse_u64(f[1], e.bytes) ||
        !parse_u64(f[2], e.last_modified_ms) || !is_session_relative_path(f[3])) {
        return false;
    }
    e.path.assign(f[3]);
    return true;
}

// "a" is [a, a+1); "a-b" is [a, b).
bool parse_range(std::string_view s, std::pair<uint64_t, uint64_t>& out) {
    const std::size_t dash = s.find('-');
    if (dash == std::string_view::npos) {
        if (!parse_u64(s, out.first) || out.first == UINT64_MAX) return false;
        out.second = out.first + 1;
        return true;
    }
    return parse_u64(s.substr(0, dash), out.first) && parse_u64(s.substr(dash + 1), out.second);
}

}  // namespace

const char* unused_media_kind_name(UnusedMediaKind kind) {
    const auto i = static_cast<uint32_t>(kind);
    return i < 4 ? kKindNames[i] : "unknown";
}

const char* unused_media_refusal_name(UnusedMediaRefusal reason) {
    const auto i = static_cast<uint32_t>(reason);
    return i < kUnusedMediaRefusalCount ? kRefusalNames[i] : "unknown";
}

bool unused_media_refusal_from_name(std::string_view s, UnusedMediaRefusal& out) {
    for (uint32_t i = 0; i < kUnusedMediaRefusalCount; ++i)
        if (s == kRefusalNames[i]) {
            out = static_cast<UnusedMediaRefusal>(i);
            return true;
        }
    return false;
}

std::string unused_media_refusal_words(const UnusedMediaRefusalInfo& info) {
    switch (info.reason) {
        case UnusedMediaRefusal::None: return {};
        case UnusedMediaRefusal::StaleToken:
            return "The session changed since the list was made. Scan again.";
        case UnusedMediaRefusal::Recording:
            return "Not while a take records: the session's audio files and its trash stay as "
                   "they are until Stop.";
        case UnusedMediaRefusal::Busy:
            return "The session is saving or closing. Try again when it is done.";
        case UnusedMediaRefusal::UnparsableSession:
            return "Session file " + info.file +
                   " could not be read, so no audio is treated as unused.";
        case UnusedMediaRefusal::BadArgument:
            return "The request named something the list does not hold" +
                   (info.file.empty() ? std::string(".") : ": " + info.file + ".");
        case UnusedMediaRefusal::NoSuchBatch:
            return "The session trash has no batch " + info.file + ".";
        case UnusedMediaRefusal::RestoreConflict:
            return "A file already exists at " + info.file + "; nothing was restored.";
        case UnusedMediaRefusal::TrashFull:
            return "The session trash holds " + std::to_string(kMaxTrashBatches) +
                   " batches. Empty or restore some first.";
        case UnusedMediaRefusal::IoError:
            return "The disk refused " + info.file + " after " + std::to_string(info.done) +
                   " files" + (info.batch.empty() ? std::string() : " (batch " + info.batch + ")") +
                   ". What was done stays done.";
    }
    return "Refused.";
}

bool is_session_relative_path(std::string_view p) {
    if (p.empty() || p.size() > kMaxUnusedPathBytes || p.front() == '/') return false;
    if (p.size() >= 2 && p[1] == ':') return false;
    if (p.find('\\') != std::string_view::npos || has_control(p, false)) return false;
    std::size_t at = 0;
    while (at <= p.size()) {
        std::size_t slash = p.find('/', at);
        if (slash == std::string_view::npos) slash = p.size();
        const std::string_view part = p.substr(at, slash - at);
        if (part.empty() || part == "." || part == "..") return false;
        at = slash + 1;
    }
    return true;
}

bool is_trash_batch_name(std::string_view n) {
    if (n.empty() || n.size() > kMaxTrashBatchBytes || n.front() == '-') return false;
    for (const char c : n)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '-')) return false;
    return true;
}

std::vector<std::pair<uint64_t, uint64_t>> unused_media_ranges(
    const std::vector<uint64_t>& indices) {
    std::vector<std::pair<uint64_t, uint64_t>> out;
    for (const uint64_t i : indices) {
        if (!out.empty() && out.back().second == i) {
            ++out.back().second;
        } else {
            out.emplace_back(i, i + 1);
        }
    }
    return out;
}

std::string validate_unused_media_report(const UnusedMediaReport& r) {
    if (static_cast<uint32_t>(r.refusal) >= kUnusedMediaRefusalCount) return "an unknown refusal";
    if (r.refusal != UnusedMediaRefusal::None) {
        if (!r.entries.empty() || r.token != 0) return "a refused report lists files";
        if (r.refused_file.empty() && r.refusal != UnusedMediaRefusal::UnparsableSession) {
            return {};
        }
        return path_refusal(r.refused_file);
    }
    if (r.token == 0) return "a report without a token";
    if (!r.refused_file.empty()) return "refused_file on a report that is not refused";
    if (r.entries.size() > kMaxUnusedEntries) return "more than the entry cap";
    std::set<std::string_view> seen;
    uint64_t sum = 0;
    for (const UnusedMediaEntry& e : r.entries) {
        if (std::string why = path_refusal(e.path); !why.empty()) return why;
        if (static_cast<uint32_t>(e.kind) > 3) return "an entry of unknown kind";
        if (!seen.insert(e.path).second) return "\"" + e.path + "\" listed twice";
        sum += e.bytes;
    }
    if (sum != r.total_bytes) return "total_bytes is not the sum of the entries";
    return {};
}

std::string validate_unused_media_remove(const UnusedMediaRemove& m) {
    if (m.token == 0) return "a remove without a token";
    if (m.ranges.empty()) return "a remove names no file";
    uint64_t end = 0;
    for (std::size_t i = 0; i < m.ranges.size(); ++i) {
        const auto& r = m.ranges[i];
        if (r.first >= r.second || r.second > kMaxUnusedEntries) return "a range out of the report";
        if (i > 0 && r.first <= end) return "ranges not ascending and apart";
        end = r.second;
    }
    return {};
}

std::string encode_unused_media_page(const UnusedMediaReport& r, uint64_t from) {
    std::string out = header(kPageKey) + "token=" + std::to_string(r.token) +
                      "\ncount=" + std::to_string(r.entries.size()) +
                      "\nfrom=" + std::to_string(from) +
                      "\ntotal=" + std::to_string(r.total_bytes) +
                      "\nmore=" + std::to_string(r.more) +
                      "\nunlisted=" + std::to_string(r.unlisted) +
                      "\nrefusal=" + unused_media_refusal_name(r.refusal) + "\n";
    if (!r.refused_file.empty()) out += "refused_file=" + r.refused_file + "\n";
    for (std::size_t i = static_cast<std::size_t>(from); i < r.entries.size(); ++i) {
        const std::string line = entry_line(r.entries[i]);
        if (out.size() + line.size() > kMaxUnusedMediaTextBytes) break;
        out += line;
    }
    return out;
}

bool decode_unused_media_page(std::string_view text, UnusedMediaPage& out, std::string& why) {
    out = UnusedMediaPage{};
    why.clear();
    bool token = false, count = false, from = false, total = false, refusal = false, file = false;
    bool more = false, unlisted = false;
    const auto number = [&](bool& seen, std::string_view k, std::string_view v, uint64_t& to) {
        return once(seen, k, kPageKey, why) && parse_u64(v, to);
    };
    const bool lines = for_each_line(text, kPageKey, why, [&](std::string_view k,
                                                              std::string_view v) {
        bool ok = true;
        if (k == "token") {
            ok = number(token, k, v, out.token);
        } else if (k == "count") {
            ok = number(count, k, v, out.count);
        } else if (k == "from") {
            ok = number(from, k, v, out.from);
        } else if (k == "total") {
            ok = number(total, k, v, out.total_bytes);
        } else if (k == "more") {
            ok = number(more, k, v, out.more);
        } else if (k == "unlisted") {
            ok = number(unlisted, k, v, out.unlisted);
        } else if (k == "refusal") {
            ok = once(refusal, k, kPageKey, why) && unused_media_refusal_from_name(v, out.refusal);
        } else if (k == "refused_file") {
            ok = once(file, k, kPageKey, why) && is_session_relative_path(v);
            if (ok) out.refused_file.assign(v);
        } else if (k == "entry") {
            UnusedMediaEntry e;
            ok = out.entries.size() < kMaxUnusedEntries && parse_entry(v, e);
            if (ok) out.entries.push_back(std::move(e));
        }
        if (!ok && why.empty()) {
            why = "unused.page " + std::string(k) + " \"" + std::string(v) + "\" does not read";
        }
        return ok;
    });
    if (!lines) return false;
    if (!token || !count || !from || !total || !refusal) {
        why = "unused.page lacks token, count, from, total or refusal";
        return false;
    }
    if (out.count > kMaxUnusedEntries || out.from > out.count ||
        out.entries.size() > out.count - out.from) {
        why = "unused.page's entries do not fit its count";
        return false;
    }
    if (out.refusal != UnusedMediaRefusal::None && (out.token != 0 || out.count != 0)) {
        why = "a refused unused.page lists files";
        return false;
    }
    if (out.refusal == UnusedMediaRefusal::None && out.token == 0) {
        why = "unused.page without a token";
        return false;
    }
    return true;
}

bool append_unused_media_page(UnusedMediaReport& report, const UnusedMediaPage& page,
                              std::string& why) {
    if (page.from == 0) {
        report = UnusedMediaReport{};
        report.token = page.token;
        report.total_bytes = page.total_bytes;
        report.more = page.more;
        report.unlisted = page.unlisted;
        report.refusal = page.refusal;
        report.refused_file = page.refused_file;
    } else if (page.token != report.token || page.from != report.entries.size()) {
        why = "a page of another report, or out of order";
        return false;
    }
    if (page.entries.empty() && page.from < page.count) {
        why = "a page that brings no entry";
        return false;
    }
    std::set<std::string_view> seen;
    for (const UnusedMediaEntry& e : report.entries) seen.insert(e.path);
    for (const UnusedMediaEntry& e : page.entries) {
        if (!seen.insert(e.path).second) {
            why = "\"" + e.path + "\" listed twice";
            return false;
        }
    }
    report.entries.insert(report.entries.end(), page.entries.begin(), page.entries.end());
    return true;
}

std::string encode_unused_media_page_request(const UnusedMediaPageRequest& q) {
    return header(kPageRequestKey) + "token=" + std::to_string(q.token) +
           "\nfrom=" + std::to_string(q.from) + "\n";
}

bool decode_unused_media_page_request(std::string_view text, UnusedMediaPageRequest& out,
                                      std::string& why) {
    out = UnusedMediaPageRequest{};
    why.clear();
    bool token = false, from = false;
    const bool lines = for_each_line(text, kPageRequestKey, why, [&](std::string_view k,
                                                                     std::string_view v) {
        if (k == "token" && once(token, k, kPageRequestKey, why)) {
            if (parse_u64(v, out.token)) return true;
        } else if (k == "from" && once(from, k, kPageRequestKey, why)) {
            if (parse_u64(v, out.from)) return true;
        } else if (k != "token" && k != "from") {
            return true;
        }
        if (why.empty()) why = "unused.page_request " + std::string(k) + " does not read";
        return false;
    });
    if (!lines) return false;
    if (!token || !from || out.token == 0) {
        why = "unused.page_request lacks its token or from";
        return false;
    }
    return true;
}

std::string encode_unused_media_remove(const UnusedMediaRemove& m) {
    std::string out = header(kRemoveKey) + "token=" + std::to_string(m.token) + "\nranges=";
    for (std::size_t i = 0; i < m.ranges.size(); ++i) {
        if (i > 0) out += ",";
        out += std::to_string(m.ranges[i].first);
        if (m.ranges[i].second != m.ranges[i].first + 1) {
            out += "-" + std::to_string(m.ranges[i].second);
        }
    }
    return out + "\n";
}

bool decode_unused_media_remove(std::string_view text, UnusedMediaRemove& out, std::string& why) {
    out = UnusedMediaRemove{};
    why.clear();
    bool token = false, ranges = false;
    const bool lines = for_each_line(text, kRemoveKey, why, [&](std::string_view k,
                                                                std::string_view v) {
        if (k == "token") {
            if (!once(token, k, kRemoveKey, why)) return false;
            if (parse_u64(v, out.token)) return true;
            why = "unused.remove token \"" + std::string(v) + "\" is not a number";
            return false;
        }
        if (k != "ranges") return true;
        if (!once(ranges, k, kRemoveKey, why)) return false;
        while (!v.empty()) {
            const std::size_t comma = v.find(',');
            std::pair<uint64_t, uint64_t> r;
            if (out.ranges.size() == kMaxUnusedEntries || !parse_range(v.substr(0, comma), r)) {
                why = "unused.remove ranges do not read";
                return false;
            }
            out.ranges.push_back(r);
            v = comma == std::string_view::npos ? std::string_view() : v.substr(comma + 1);
        }
        return true;
    });
    if (!lines) return false;
    if (!token || !ranges) {
        why = "unused.remove lacks its token or ranges";
        return false;
    }
    why = validate_unused_media_remove(out);
    return why.empty();
}

}  // namespace sonora::api

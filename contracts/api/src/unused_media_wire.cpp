// SPDX-License-Identifier: GPL-3.0-or-later
//
// The remove-unused-audio texts (ADR-0358, protocol 121).
#include "sonora/api/unused_media.h"

#include <cstdint>
#include <functional>
#include <set>

namespace sonora::api {

namespace {

constexpr const char* kReportKey = "unused.report";
constexpr const char* kRemoveKey = "unused.remove";
constexpr const char* kRefusalKey = "unused.refusal";
constexpr const char* kTrashKey = "trash.list";

constexpr const char* kKindNames[] = {"take", "import", "render", "sidecar"};
constexpr const char* kRefusalNames[] = {"none",          "stale_token",       "recording",
                                         "busy",          "unparsable_session", "not_in_report",
                                         "no_such_batch", "restore_conflict"};

using LineFn = std::function<bool(std::string_view key, std::string_view value)>;

bool parse_u64(std::string_view s, uint64_t& out) {
    if (s.empty() || s.size() > 20) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        const uint64_t d = static_cast<uint64_t>(c - '0');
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

// Walks "key=value\n" lines after the "<format>=<n>" line; a value holds no
// control byte but a tab.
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
            if (key != format || !parse_u64(value, n) || n == 0) {
                why = std::string("not a ") + format + " text";
                return false;
            }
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

bool parse_kind(std::string_view s, UnusedMediaKind& out) {
    for (uint32_t i = 0; i < 4; ++i)
        if (s == kKindNames[i]) {
            out = static_cast<UnusedMediaKind>(i);
            return true;
        }
    return false;
}

bool parse_refusal(std::string_view s, UnusedMediaRefusal& out) {
    for (uint32_t i = 0; i < 8; ++i)
        if (s == kRefusalNames[i]) {
            out = static_cast<UnusedMediaRefusal>(i);
            return true;
        }
    return false;
}

std::string path_refusal(std::string_view path) {
    if (!is_session_relative_path(path)) {
        return "\"" + std::string(path) + "\" is not a path inside the session folder";
    }
    return {};
}

std::string entries_refusal(const std::vector<UnusedMediaEntry>& entries, uint64_t total) {
    if (entries.size() > kMaxUnusedEntries) return "more than the entry cap";
    std::set<std::string_view> seen;
    uint64_t sum = 0;
    for (const UnusedMediaEntry& e : entries) {
        if (std::string why = path_refusal(e.path); !why.empty()) return why;
        if (static_cast<uint32_t>(e.kind) > 3) return "an entry of unknown kind";
        if (!seen.insert(e.path).second) return "\"" + e.path + "\" listed twice";
        sum += e.bytes;
    }
    if (sum != total) return "total_bytes is not the sum of the entries";
    return {};
}

}  // namespace

const char* unused_media_kind_name(UnusedMediaKind kind) {
    const auto i = static_cast<uint32_t>(kind);
    return i < 4 ? kKindNames[i] : "unknown";
}

const char* unused_media_refusal_name(UnusedMediaRefusal reason) {
    const auto i = static_cast<uint32_t>(reason);
    return i < 8 ? kRefusalNames[i] : "unknown";
}

std::string unused_media_refusal_words(const UnusedMediaRefusalInfo& info) {
    switch (info.reason) {
        case UnusedMediaRefusal::None: return {};
        case UnusedMediaRefusal::StaleToken:
            return "The session changed since the list was made. Scan again.";
        case UnusedMediaRefusal::Recording:
            return "Unused audio cannot be removed while a take records.";
        case UnusedMediaRefusal::Busy:
            return "The session is saving or closing. Try again when it is done.";
        case UnusedMediaRefusal::UnparsableSession:
            return "Session file " + info.file +
                   " could not be read, so no audio is treated as unused.";
        case UnusedMediaRefusal::NotInReport:
            return info.file + " was not in the list of unused audio.";
        case UnusedMediaRefusal::NoSuchBatch:
            return "The session trash has no batch " + info.file + ".";
        case UnusedMediaRefusal::RestoreConflict:
            return "A file already exists at " + info.file + "; nothing was restored.";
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
    if (n.empty() || n.size() > kMaxTrashBatchBytes) return false;
    for (const char c : n)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '-')) return false;
    return true;
}

std::string validate_unused_media_report(const UnusedMediaReport& r) {
    if (static_cast<uint32_t>(r.refusal) > 7) return "a refusal of unknown kind";
    if (r.refusal != UnusedMediaRefusal::None) {
        if (!r.entries.empty() || r.token != 0) return "a refused report lists files";
        if (r.refused_file.empty() && r.refusal != UnusedMediaRefusal::UnparsableSession) {
            return {};
        }
        return path_refusal(r.refused_file);
    }
    if (r.token == 0) return "a report without a token";
    if (!r.refused_file.empty()) return "refused_file on a report that is not refused";
    return entries_refusal(r.entries, r.total_bytes);
}

std::string validate_unused_media_remove(const UnusedMediaRemove& m) {
    if (m.token == 0) return "a remove without a token";
    if (m.paths.empty()) return "a remove names no file";
    if (m.paths.size() > kMaxUnusedEntries) return "more than the entry cap";
    std::set<std::string_view> seen;
    for (const std::string& p : m.paths) {
        if (std::string why = path_refusal(p); !why.empty()) return why;
        if (!seen.insert(p).second) return "\"" + p + "\" listed twice";
    }
    return {};
}

std::string validate_trash_list(const TrashList& l) {
    if (l.batches.size() > kMaxTrashBatches) return "more than the batch cap";
    std::set<std::string_view> seen;
    for (const TrashBatch& b : l.batches) {
        if (!is_trash_batch_name(b.name)) return "batch \"" + b.name + "\" is not a batch name";
        if (!seen.insert(b.name).second) return "batch " + b.name + " listed twice";
    }
    return {};
}

std::string encode_unused_media_report(const UnusedMediaReport& r) {
    std::string out = std::string(kReportKey) + "=" + std::to_string(kUnusedMediaFormat) +
                      "\ntoken=" + std::to_string(r.token) +
                      "\ntotal=" + std::to_string(r.total_bytes) +
                      "\nrefusal=" + unused_media_refusal_name(r.refusal) + "\n";
    if (!r.refused_file.empty()) out += "refused_file=" + r.refused_file + "\n";
    for (const UnusedMediaEntry& e : r.entries) {
        out += std::string("entry=") + unused_media_kind_name(e.kind) + "\t" +
               std::to_string(e.bytes) + "\t" + std::to_string(e.last_modified_ms) + "\t" +
               e.path + "\n";
    }
    return out;
}

std::string encode_unused_media_remove(const UnusedMediaRemove& m) {
    std::string out = std::string(kRemoveKey) + "=" + std::to_string(kUnusedMediaFormat) +
                      "\ntoken=" + std::to_string(m.token) + "\n";
    for (const std::string& p : m.paths) out += "path=" + p + "\n";
    return out;
}

std::string encode_unused_media_refusal(const UnusedMediaRefusalInfo& info) {
    std::string out = std::string(kRefusalKey) + "=" + std::to_string(kUnusedMediaFormat) +
                      "\nreason=" + unused_media_refusal_name(info.reason) + "\n";
    if (!info.file.empty()) out += "file=" + info.file + "\n";
    return out;
}

std::string encode_trash_list(const TrashList& l) {
    std::string out = std::string(kTrashKey) + "=" + std::to_string(kUnusedMediaFormat) + "\n";
    for (const TrashBatch& b : l.batches) {
        out += "batch=" + b.name + "\t" + std::to_string(b.files) + "\t" +
               std::to_string(b.bytes) + "\n";
    }
    return out;
}

bool decode_unused_media_report(std::string_view text, UnusedMediaReport& out, std::string& why) {
    out = UnusedMediaReport{};
    why.clear();
    bool token = false, total = false, refusal = false, file = false;
    const bool lines = for_each_line(text, kReportKey, why, [&](std::string_view k,
                                                                std::string_view v) {
        if (k == "token") {
            if (!once(token, k, kReportKey, why)) return false;
            if (parse_u64(v, out.token)) return true;
        } else if (k == "total") {
            if (!once(total, k, kReportKey, why)) return false;
            if (parse_u64(v, out.total_bytes)) return true;
        } else if (k == "refusal") {
            if (!once(refusal, k, kReportKey, why)) return false;
            if (parse_refusal(v, out.refusal)) return true;
        } else if (k == "refused_file") {
            if (!once(file, k, kReportKey, why)) return false;
            out.refused_file.assign(v);
            return true;
        } else if (k == "entry") {
            if (out.entries.size() == kMaxUnusedEntries) {
                why = "unused.report has more than the entry cap";
                return false;
            }
            const auto f = split_tabs(v, 4);
            UnusedMediaEntry e;
            if (f.size() == 4 && parse_kind(f[0], e.kind) && parse_u64(f[1], e.bytes) &&
                parse_u64(f[2], e.last_modified_ms)) {
                e.path.assign(f[3]);
                out.entries.push_back(std::move(e));
                return true;
            }
        } else {
            return true;
        }
        why = "unused.report " + std::string(k) + " \"" + std::string(v) + "\" does not read";
        return false;
    });
    if (!lines) return false;
    if (!token || !total || !refusal) {
        why = "unused.report lacks token, total or refusal";
        return false;
    }
    why = validate_unused_media_report(out);
    return why.empty();
}

bool decode_unused_media_remove(std::string_view text, UnusedMediaRemove& out, std::string& why) {
    out = UnusedMediaRemove{};
    why.clear();
    bool token = false;
    const bool lines = for_each_line(text, kRemoveKey, why, [&](std::string_view k,
                                                                std::string_view v) {
        if (k == "token") {
            if (!once(token, k, kRemoveKey, why)) return false;
            if (parse_u64(v, out.token)) return true;
            why = "unused.remove token \"" + std::string(v) + "\" is not a number";
            return false;
        }
        if (k == "path") {
            if (out.paths.size() == kMaxUnusedEntries) {
                why = "unused.remove has more than the entry cap";
                return false;
            }
            out.paths.emplace_back(v);
        }
        return true;
    });
    if (!lines) return false;
    if (!token) {
        why = "unused.remove lacks its token";
        return false;
    }
    why = validate_unused_media_remove(out);
    return why.empty();
}

bool decode_unused_media_refusal(std::string_view text, UnusedMediaRefusalInfo& out,
                                 std::string& why) {
    out = UnusedMediaRefusalInfo{};
    why.clear();
    bool reason = false, file = false;
    const bool lines = for_each_line(text, kRefusalKey, why, [&](std::string_view k,
                                                                 std::string_view v) {
        if (k == "reason") {
            if (!once(reason, k, kRefusalKey, why)) return false;
            if (parse_refusal(v, out.reason) && out.reason != UnusedMediaRefusal::None) return true;
            why = "unused.refusal reason \"" + std::string(v) + "\" is not one this version knows";
            return false;
        }
        if (k == "file") {
            if (!once(file, k, kRefusalKey, why)) return false;
            if (v.size() <= kMaxUnusedPathBytes && v.find('\t') == std::string_view::npos) {
                out.file.assign(v);
                return true;
            }
            why = "unused.refusal file does not read";
            return false;
        }
        return true;
    });
    if (!lines) return false;
    if (!reason) {
        why = "unused.refusal lacks its reason";
        return false;
    }
    return true;
}

bool decode_trash_list(std::string_view text, TrashList& out, std::string& why) {
    out = TrashList{};
    why.clear();
    const bool lines = for_each_line(text, kTrashKey, why, [&](std::string_view k,
                                                               std::string_view v) {
        if (k != "batch") return true;
        if (out.batches.size() == kMaxTrashBatches) {
            why = "trash.list has more than the batch cap";
            return false;
        }
        const auto f = split_tabs(v, 3);
        TrashBatch b;
        if (f.size() != 3 || !parse_u64(f[1], b.files) || !parse_u64(f[2], b.bytes)) {
            why = "trash.list batch \"" + std::string(v) + "\" does not read";
            return false;
        }
        b.name.assign(f[0]);
        out.batches.push_back(std::move(b));
        return true;
    });
    if (!lines) return false;
    why = validate_trash_list(out);
    return why.empty();
}

}  // namespace sonora::api

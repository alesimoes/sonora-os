// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session trash's texts and the refusal (ADR-0358, protocol 121).
#include <set>

#include "sonora/api/unused_media.h"
#include "unused_media_text.h"

namespace sonora::api {

using namespace unused_text;

namespace {

constexpr const char* kRemovedKey = "unused.removed";
constexpr const char* kRefusalKey = "unused.refusal";
constexpr const char* kTrashKey = "trash.list";
constexpr const char* kPurgeKey = "trash.purge";

}  // namespace

std::string validate_trash_list(const TrashList& l) {
    if (l.batches.size() > kMaxTrashBatches) return "more than the batch cap";
    std::set<std::string_view> seen;
    for (const TrashBatch& b : l.batches) {
        if (!is_trash_batch_name(b.name)) return "batch \"" + b.name + "\" is not a batch name";
        if (!seen.insert(b.name).second) return "batch " + b.name + " listed twice";
    }
    return {};
}

std::string validate_trash_purge(const TrashPurge& p) {
    if (p.batches.empty()) return "a purge names no batch";
    if (p.batches.size() > kMaxTrashBatches) return "more than the batch cap";
    std::set<std::string_view> seen;
    for (const std::string& b : p.batches) {
        if (!is_trash_batch_name(b)) return "\"" + b + "\" is not a batch name";
        if (!seen.insert(b).second) return "batch " + b + " named twice";
    }
    return {};
}

std::string encode_unused_media_removed(const UnusedMediaRemoved& m) {
    return header(kRemovedKey) + "batch=" + m.batch + "\nfiles=" + std::to_string(m.files) +
           "\nbytes=" + std::to_string(m.bytes) + "\n";
}

bool decode_unused_media_removed(std::string_view text, UnusedMediaRemoved& out,
                                 std::string& why) {
    out = UnusedMediaRemoved{};
    why.clear();
    bool batch = false, files = false, bytes = false;
    const bool lines = for_each_line(text, kRemovedKey, why, [&](std::string_view k,
                                                                 std::string_view v) {
        bool ok = true;
        if (k == "batch") {
            ok = once(batch, k, kRemovedKey, why) && is_trash_batch_name(v);
            if (ok) out.batch.assign(v);
        } else if (k == "files") {
            ok = once(files, k, kRemovedKey, why) && parse_u64(v, out.files);
        } else if (k == "bytes") {
            ok = once(bytes, k, kRemovedKey, why) && parse_u64(v, out.bytes);
        }
        if (!ok && why.empty()) why = "unused.removed " + std::string(k) + " does not read";
        return ok;
    });
    if (!lines) return false;
    if (!batch || !files || !bytes) {
        why = "unused.removed lacks batch, files or bytes";
        return false;
    }
    return true;
}

std::string encode_unused_media_refusal(const UnusedMediaRefusalInfo& info) {
    std::string out = header(kRefusalKey) + "reason=" + unused_media_refusal_name(info.reason) +
                      "\ndone=" + std::to_string(info.done) + "\n";
    if (!info.file.empty()) out += "file=" + info.file + "\n";
    if (!info.batch.empty()) out += "batch=" + info.batch + "\n";
    return out;
}

bool decode_unused_media_refusal(std::string_view text, UnusedMediaRefusalInfo& out,
                                 std::string& why) {
    out = UnusedMediaRefusalInfo{};
    why.clear();
    bool reason = false, file = false, batch = false, done = false;
    const bool lines = for_each_line(text, kRefusalKey, why, [&](std::string_view k,
                                                                 std::string_view v) {
        bool ok = true;
        if (k == "reason") {
            ok = once(reason, k, kRefusalKey, why) &&
                 unused_media_refusal_from_name(v, out.reason) &&
                 out.reason != UnusedMediaRefusal::None;
        } else if (k == "done") {
            ok = once(done, k, kRefusalKey, why) && parse_u64(v, out.done);
        } else if (k == "file") {
            // The engine's words for what it could not handle: a path, a
            // batch, or a name it read from the disk, so only the size and
            // the tab are checked.
            ok = once(file, k, kRefusalKey, why) && v.size() <= kMaxUnusedPathBytes &&
                 v.find('\t') == std::string_view::npos;
            if (ok) out.file.assign(v);
        } else if (k == "batch") {
            ok = once(batch, k, kRefusalKey, why) && is_trash_batch_name(v);
            if (ok) out.batch.assign(v);
        }
        if (!ok && why.empty()) why = "unused.refusal " + std::string(k) + " does not read";
        return ok;
    });
    if (!lines) return false;
    if (!reason) {
        why = "unused.refusal lacks its reason";
        return false;
    }
    return true;
}

std::string encode_trash_list(const TrashList& l) {
    std::string out = header(kTrashKey);
    for (const TrashBatch& b : l.batches) {
        out += "batch=" + b.name + "\t" + std::to_string(b.created_ms) + "\t" +
               std::to_string(b.files) + "\t" + std::to_string(b.bytes) + "\n";
    }
    return out;
}

bool decode_trash_list(std::string_view text, TrashList& out, std::string& why) {
    out = TrashList{};
    why.clear();
    const bool lines = for_each_line(text, kTrashKey, why, [&](std::string_view k,
                                                               std::string_view v) {
        if (k != "batch") return true;
        const auto f = split_tabs(v, 4);
        TrashBatch b;
        if (out.batches.size() == kMaxTrashBatches || f.size() != 4 ||
            !parse_u64(f[1], b.created_ms) || !parse_u64(f[2], b.files) ||
            !parse_u64(f[3], b.bytes)) {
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

std::string encode_trash_purge(const TrashPurge& p) {
    std::string out = header(kPurgeKey);
    for (const std::string& b : p.batches) out += "batch=" + b + "\n";
    return out;
}

bool decode_trash_purge(std::string_view text, TrashPurge& out, std::string& why) {
    out = TrashPurge{};
    why.clear();
    const bool lines = for_each_line(text, kPurgeKey, why, [&](std::string_view k,
                                                               std::string_view v) {
        if (k != "batch") return true;
        if (out.batches.size() == kMaxTrashBatches) {
            why = "trash.purge names more than the batch cap";
            return false;
        }
        out.batches.emplace_back(v);
        return true;
    });
    if (!lines) return false;
    why = validate_trash_purge(out);
    return why.empty();
}

}  // namespace sonora::api

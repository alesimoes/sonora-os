// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/session_trash.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>

#include "session_trash_manifest.h"
#include "sonora/media_folder_disk.h"
#include "sonora/media_references.h"
#include "sonora/platform/file.h"

namespace sonora {

namespace fs = std::filesystem;
using api::UnusedMediaRefusal;
using api::UnusedMediaRefusalInfo;

namespace {

bool digits(const std::string& s, std::size_t at, std::size_t n) {
    if (at + n > s.size()) return false;
    for (std::size_t i = at; i < at + n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

uint64_t system_now_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

// std::localtime shares its storage with every caller; one lock for ours
// (export_file.cpp does the same; localtime_r is POSIX, ADR-0008).
std::string local_stamp(uint64_t ms) {
    static std::mutex mutex;
    const std::time_t t = static_cast<std::time_t>(ms / 1000);
    std::tm local{};
    {
        const std::lock_guard<std::mutex> lock(mutex);
        const std::tm* p = std::localtime(&t);
        if (p == nullptr) return "1970-01-01-0000";
        local = *p;
    }
    char text[32];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d-%02d%02d", local.tm_year + 1900,
                  local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min);
    return text;
}

bool real_dir(const fs::path& p) {
    std::error_code ec;
    const fs::file_status s = fs::symlink_status(p, ec);
    return !ec && fs::is_directory(s);
}

bool lexists(const fs::path& p) {
    std::error_code ec;
    return fs::symlink_status(p, ec).type() != fs::file_type::not_found;
}

UnusedMediaRefusalInfo refusal(UnusedMediaRefusal reason, std::string file,
                               std::string batch = {}, uint64_t done = 0) {
    UnusedMediaRefusalInfo r;
    r.reason = reason;
    r.file = std::move(file);
    r.batch = std::move(batch);
    r.done = done;
    return r;
}

// The Trash folder, made when missing. A symlink there is refused: the
// renames would land wherever it points.
bool trash_folder(const std::string& folder, bool make, fs::path& out, std::string& why) {
    out = fs::path(folder) / kSessionTrashDir;
    std::error_code ec;
    const fs::file_status s = fs::symlink_status(out, ec);
    if (s.type() == fs::file_type::not_found) {
        if (!make) return true;
        if (!fs::create_directory(out, ec) || ec) {
            why = "cannot create " + out.string() + ": " + ec.message();
            return false;
        }
        platform::sync_directory(folder);
        return true;
    }
    if (ec || !fs::is_directory(s)) {
        why = out.string() + " is not a folder";
        return false;
    }
    return true;
}

// Every existing ancestor of `path` below `root` is a real folder.
bool real_parents(const fs::path& root, const std::string& path, std::string& why) {
    fs::path at = root;
    const fs::path rel = fs::path(path).parent_path();
    for (const fs::path& part : rel) {
        at /= part;
        std::error_code ec;
        const fs::file_status s = fs::symlink_status(at, ec);
        if (s.type() == fs::file_type::not_found) return true;
        if (ec || !fs::is_directory(s)) {
            why = at.string() + " is not a folder";
            return false;
        }
    }
    return true;
}

// Syncs each folder; `failed` names the first that would not, relative to
// the session folder.
void sync_all(const std::string& folder, const std::set<std::string>& dirs, std::string& failed) {
    for (const std::string& d : dirs) {
        if (!platform::sync_directory(d) && failed.empty()) {
            failed = fs::path(d).lexically_relative(folder).generic_string();
        }
    }
}

}  // namespace

bool is_session_trash_batch(const std::string& n) {
    if (n.size() < 15 || !digits(n, 0, 4) || n[4] != '-' || !digits(n, 5, 2) || n[7] != '-' ||
        !digits(n, 8, 2) || n[10] != '-' || !digits(n, 11, 4)) {
        return false;
    }
    if (n.size() == 15) return true;
    if (n[15] != '-' || n.size() < 17 || n.size() > 22 || n[16] == '0') return false;
    if (!digits(n, 16, n.size() - 16)) return false;
    return n.size() > 17 || n[16] != '1';
}

SessionTrash::SessionTrash(Clock clock) : clock_(std::move(clock)) {
    if (!clock_.now_ms) clock_.now_ms = system_now_ms;
    if (!clock_.stamp) clock_.stamp = local_stamp;
}

std::string SessionTrash::free_name(const std::string& folder, uint64_t now_ms) {
    const std::string base = clock_.stamp(now_ms);
    const fs::path trash = fs::path(folder) / kSessionTrashDir;
    for (int n = 1;; ++n) {
        const std::string name = n == 1 ? base : base + "-" + std::to_string(n);
        if (issued_.count(folder + "\n" + name) != 0 || lexists(trash / name)) continue;
        issued_.insert(folder + "\n" + name);
        return name;
    }
}

UnusedMediaRefusalInfo SessionTrash::move(const std::string& folder,
                                          const std::vector<api::UnusedMediaEntry>& files,
                                          api::UnusedMediaRemoved& out) {
    api::TrashList now;
    std::string why;
    if (!list(folder, now, why)) return refusal(UnusedMediaRefusal::IoError, kSessionTrashDir);
    if (now.batches.size() >= api::kMaxTrashBatches) {
        return refusal(UnusedMediaRefusal::TrashFull, {});
    }
    TrashManifest m;
    for (const api::UnusedMediaEntry& e : files) {
        if (!plain_media_file(folder, e.path, why)) return refusal(UnusedMediaRefusal::IoError, e.path);
        TrashManifest::Item item;
        item.path = e.path;
        item.bytes = e.bytes;
        if (!trash_head_sha256((fs::path(folder) / e.path).string(), item.head_sha256)) {
            return refusal(UnusedMediaRefusal::IoError, e.path);
        }
        m.items.push_back(std::move(item));
    }
    fs::path trash;
    if (!trash_folder(folder, true, trash, why)) return refusal(UnusedMediaRefusal::IoError, kSessionTrashDir);
    m.created_ms = clock_.now_ms();
    fs::path dir;
    for (;;) {
        m.batch = free_name(folder, m.created_ms);
        dir = trash / m.batch;
        std::error_code ec;
        if (fs::create_directory(dir, ec)) break;
        if (ec) return refusal(UnusedMediaRefusal::IoError, std::string(kSessionTrashDir) + "/" + m.batch);
    }
    const std::string batch_rel = std::string(kSessionTrashDir) + "/" + m.batch;
    std::set<std::string> touched{trash.string(), dir.string()};
    std::string unsynced;
    sync_all(folder, touched, unsynced);
    // Written before the first rename: a power cut mid-move leaves a batch
    // that still says what it was meant to hold.
    if (!write_trash_manifest(dir.string(), m, why)) {
        std::error_code ec;
        fs::remove(dir, ec);
        return refusal(UnusedMediaRefusal::IoError, batch_rel + "/" + kTrashManifest, m.batch);
    }
    TrashManifest moved = m;
    moved.items.clear();
    for (const TrashManifest::Item& item : m.items) {
        const fs::path from = fs::path(folder) / item.path;
        const fs::path to = dir / item.path;
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        bool ok = !ec && plain_media_file(folder, item.path, why) && !lexists(to);
        if (ok) {
            fs::rename(from, to, ec);
            ok = !ec;
        }
        if (!ok) {
            write_trash_manifest(dir.string(), moved, why);
            sync_all(folder, touched, unsynced);
            return refusal(UnusedMediaRefusal::IoError, item.path, m.batch, moved.items.size());
        }
        touched.insert(from.parent_path().string());
        touched.insert(to.parent_path().string());
        moved.items.push_back(item);
        out.bytes += item.bytes;
    }
    sync_all(folder, touched, unsynced);
    out.batch = m.batch;
    out.files = moved.items.size();
    if (!unsynced.empty()) {
        return refusal(UnusedMediaRefusal::IoError, unsynced, m.batch, moved.items.size());
    }
    return {};
}

bool SessionTrash::list(const std::string& folder, api::TrashList& out, std::string& why) {
    out.batches.clear();
    fs::path trash;
    if (!trash_folder(folder, false, trash, why)) return false;
    if (!real_dir(trash)) return true;
    std::error_code ec;
    for (fs::directory_iterator it(trash, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (!is_session_trash_batch(name) || !real_dir(it->path())) continue;
        issued_.insert(folder + "\n" + name);
        TrashManifest m;
        std::string bad;
        // A folder without our manifest is no batch of ours: never listed,
        // so never purged.
        if (!read_trash_manifest(it->path().string(), m, bad) || m.batch != name) continue;
        api::TrashBatch b;
        b.name = name;
        b.created_ms = m.created_ms;
        b.files = m.items.size();
        for (const TrashManifest::Item& item : m.items) b.bytes += item.bytes;
        out.batches.push_back(std::move(b));
    }
    if (ec) {
        why = "cannot list " + trash.string() + ": " + ec.message();
        return false;
    }
    std::sort(out.batches.begin(), out.batches.end(),
              [](const api::TrashBatch& a, const api::TrashBatch& b) {
                  return a.created_ms != b.created_ms ? a.created_ms < b.created_ms : a.name < b.name;
              });
    if (out.batches.size() > api::kMaxTrashBatches) out.batches.resize(api::kMaxTrashBatches);
    return true;
}

UnusedMediaRefusalInfo SessionTrash::restore(const std::string& folder, const std::string& batch) {
    if (!api::is_trash_batch_name(batch) || !is_session_trash_batch(batch)) {
        return refusal(UnusedMediaRefusal::BadArgument, batch);
    }
    fs::path trash;
    std::string why;
    if (!trash_folder(folder, false, trash, why)) return refusal(UnusedMediaRefusal::IoError, kSessionTrashDir);
    const fs::path dir = trash / batch;
    const std::string batch_rel = std::string(kSessionTrashDir) + "/" + batch;
    TrashManifest m;
    if (!real_dir(dir) || !read_trash_manifest(dir.string(), m, why) || m.batch != batch) {
        return refusal(UnusedMediaRefusal::NoSuchBatch, batch);
    }
    // Every check before the first rename: a conflict moves nothing.
    std::vector<const TrashManifest::Item*> present;
    for (const TrashManifest::Item& item : m.items) {
        if (!lexists(dir / item.path)) continue;   // back already, by hand or an earlier run
        if (!plain_media_file(dir.string(), item.path, why)) {
            return refusal(UnusedMediaRefusal::IoError, batch_rel + "/" + item.path, batch);
        }
        if (lexists(fs::path(folder) / item.path)) {
            return refusal(UnusedMediaRefusal::RestoreConflict, item.path, batch);
        }
        if (!real_parents(fs::path(folder), item.path, why)) {
            return refusal(UnusedMediaRefusal::IoError, item.path, batch);
        }
        present.push_back(&item);
    }
    std::set<std::string> touched{trash.string(), dir.string()};
    std::string unsynced;
    uint64_t done = 0;
    for (std::size_t i = 0; i < present.size(); ++i) {
        const TrashManifest::Item& item = *present[i];
        const fs::path from = dir / item.path;
        const fs::path to = fs::path(folder) / item.path;
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        bool ok = !ec && real_parents(fs::path(folder), item.path, why) && !lexists(to);
        if (ok) {
            fs::rename(from, to, ec);
            ok = !ec;
        }
        if (!ok) {
            TrashManifest rest = m;
            rest.items.clear();
            for (std::size_t k = i; k < present.size(); ++k) rest.items.push_back(*present[k]);
            write_trash_manifest(dir.string(), rest, why);
            sync_all(folder, touched, unsynced);
            return refusal(UnusedMediaRefusal::IoError, item.path, batch, done);
        }
        touched.insert(from.parent_path().string());
        touched.insert(to.parent_path().string());
        ++done;
    }
    sync_all(folder, touched, unsynced);
    remove_trash_batch_if_empty(dir.string());
    sync_all(folder, {trash.string()}, unsynced);
    if (!unsynced.empty()) return refusal(UnusedMediaRefusal::IoError, unsynced, batch, done);
    return {};
}

UnusedMediaRefusalInfo SessionTrash::purge(const std::string& folder,
                                           const std::vector<std::string>& batches) {
    if (batches.empty()) return refusal(UnusedMediaRefusal::BadArgument, {});
    std::set<std::string> seen;
    for (const std::string& b : batches) {
        if (!api::is_trash_batch_name(b) || !is_session_trash_batch(b) || !seen.insert(b).second) {
            return refusal(UnusedMediaRefusal::BadArgument, b);
        }
    }
    fs::path trash;
    std::string why;
    if (!trash_folder(folder, false, trash, why)) return refusal(UnusedMediaRefusal::IoError, kSessionTrashDir);
    for (const std::string& b : batches) {
        TrashManifest m;
        if (!real_dir(trash / b) || !read_trash_manifest((trash / b).string(), m, why) || m.batch != b) {
            return refusal(UnusedMediaRefusal::NoSuchBatch, b);
        }
    }
    uint64_t done = 0;
    UnusedMediaRefusalInfo left;
    for (const std::string& b : batches) {
        std::string failed;
        std::string other;
        if (!unlink_trash_batch((trash / b).string(), done, failed, other)) {
            const std::string rel =
                failed.empty() ? std::string(kSessionTrashDir) + "/" + b
                               : fs::path(failed).lexically_relative(folder).generic_string();
            return refusal(UnusedMediaRefusal::IoError, rel, b, done);
        }
        if (!other.empty() && left.file.empty()) {
            left = refusal(UnusedMediaRefusal::IoError,
                           fs::path(other).lexically_relative(folder).generic_string(), b);
        }
    }
    std::string unsynced;
    sync_all(folder, {trash.string()}, unsynced);
    if (!unsynced.empty()) return refusal(UnusedMediaRefusal::IoError, unsynced, {}, done);
    // Something the purge did not put there and so did not delete: named,
    // so the operator sees why the batch is still listed.
    if (!left.file.empty()) {
        left.done = done;
        return left;
    }
    return {};
}

}  // namespace sonora

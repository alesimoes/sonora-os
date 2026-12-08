// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/unused_media_service.h"

#include <chrono>
#include <map>
#include <random>
#include <utility>

#include "sonora/media_folder_disk.h"
#include "sonora/session_files/session_writers.h"

namespace sonora {

using api::UnusedMediaRefusal;
using api::UnusedMediaRefusalInfo;

namespace {

std::string refused(UnusedMediaRefusal reason, bool& ok, std::string file = {}) {
    UnusedMediaRefusalInfo r;
    r.reason = reason;
    r.file = std::move(file);
    ok = false;
    return api::encode_unused_media_refusal(r);
}

// A refused scan is an Ok page whose `refusal` is set (the contract).
std::string refused_page(UnusedMediaRefusal reason, const std::string& file, bool& ok) {
    api::UnusedMediaReport r;
    r.refusal = reason;
    r.refused_file = file;
    if (!api::validate_unused_media_report(r).empty()) {
        r.refusal = UnusedMediaRefusal::Busy;
        r.refused_file.clear();
    }
    ok = true;
    return api::encode_unused_media_page(r, 0);
}

uint64_t first_token() {
    std::random_device rd;
    const uint64_t t = (static_cast<uint64_t>(rd()) << 32) ^ rd() ^
                       static_cast<uint64_t>(
                           std::chrono::steady_clock::now().time_since_epoch().count());
    return t == 0 ? 1 : t;
}

}  // namespace

UnusedMediaService::UnusedMediaService(UnusedMediaDeps deps, SessionTrash::Clock clock)
    : deps_(std::move(deps)), trash_(std::move(clock)), next_token_(first_token()) {}

bool UnusedMediaService::is_command(const std::string& c) {
    return c == api::kCommandScanUnusedMedia || c == api::kCommandUnusedMediaPage ||
           c == api::kCommandRemoveUnusedMedia || c == api::kCommandListSessionTrash ||
           c == api::kCommandRestoreTrash || c == api::kCommandPurgeTrash;
}

bool UnusedMediaService::handle(const std::string& command, const std::string& argument, bool& ok,
                                std::string& text) {
    // Held for the whole command, so a copy cannot start between the look
    // for writers and the last rename.
    session_files::SessionWritersGate gate;
    writers_busy_ = false;
    if (command == api::kCommandScanUnusedMedia || command == api::kCommandRemoveUnusedMedia ||
        command == api::kCommandRestoreTrash) {
        const std::string folder = deps_.folder();
        writers_busy_ = !folder.empty() && !gate.acquire(folder);
    }
    if (command == api::kCommandScanUnusedMedia) {
        text = argument.empty() ? scan(ok) : refused(UnusedMediaRefusal::BadArgument, ok);
    } else if (command == api::kCommandUnusedMediaPage) {
        text = page(argument, ok);
    } else if (command == api::kCommandRemoveUnusedMedia) {
        text = remove(argument, ok);
    } else if (command == api::kCommandListSessionTrash) {
        text = argument.empty() ? list(ok) : refused(UnusedMediaRefusal::BadArgument, ok);
    } else if (command == api::kCommandRestoreTrash) {
        text = restore(argument, ok);
    } else if (command == api::kCommandPurgeTrash) {
        text = purge(argument, ok);
    } else {
        return false;
    }
    return true;
}

UnusedMediaRefusal UnusedMediaService::state_refusal() const {
    if (deps_.recording()) return UnusedMediaRefusal::Recording;
    if (writers_busy_ || deps_.busy() || deps_.folder().empty()) return UnusedMediaRefusal::Busy;
    return UnusedMediaRefusal::None;
}

UnusedScan UnusedMediaService::scan_now(const std::string& folder) {
    std::vector<std::string> named;
    document_media_paths(deps_.document(), named);
    for (std::string& p : deps_.pending_paths()) named.push_back(std::move(p));
    DiskMediaFolder disk(folder);
    return scan_unused_media(folder, named, disk, disk, disk, &disk);
}

std::string UnusedMediaService::scan(bool& ok) {
    kept_ = Kept{};
    const UnusedMediaRefusal state = state_refusal();
    if (state != UnusedMediaRefusal::None) return refused_page(state, {}, ok);
    Kept k;
    k.folder = deps_.folder();
    k.generation = deps_.generation();
    k.revision = deps_.document().revision;
    UnusedScan s = scan_now(k.folder);
    if (s.report.refusal != UnusedMediaRefusal::None) {
        return refused_page(s.report.refusal, s.report.refused_file, ok);
    }
    s.report.token = next_token_++;
    if (next_token_ == 0) next_token_ = 1;
    if (!api::validate_unused_media_report(s.report).empty()) {
        return refused_page(UnusedMediaRefusal::Busy, {}, ok);
    }
    k.report = std::move(s.report);
    k.files = std::move(s.files);
    kept_ = std::move(k);
    ok = true;
    return api::encode_unused_media_page(kept_.report, 0);
}

std::string UnusedMediaService::page(const std::string& argument, bool& ok) {
    api::UnusedMediaPageRequest q;
    std::string why;
    if (!api::decode_unused_media_page_request(argument, q, why)) {
        return refused(UnusedMediaRefusal::BadArgument, ok);
    }
    if (kept_.report.token == 0 || q.token != kept_.report.token ||
        kept_.generation != deps_.generation() || kept_.folder != deps_.folder()) {
        return refused(UnusedMediaRefusal::StaleToken, ok);
    }
    if (q.from > kept_.report.entries.size()) return refused(UnusedMediaRefusal::BadArgument, ok);
    ok = true;
    return api::encode_unused_media_page(kept_.report, q.from);
}

std::string UnusedMediaService::remove(const std::string& argument, bool& ok) {
    const UnusedMediaRefusal state = state_refusal();
    if (state != UnusedMediaRefusal::None) return refused(state, ok);
    api::UnusedMediaRemove m;
    std::string why;
    if (!api::decode_unused_media_remove(argument, m, why) ||
        !api::validate_unused_media_remove(m).empty()) {
        return refused(UnusedMediaRefusal::BadArgument, ok);
    }
    if (kept_.report.token == 0 || m.token != kept_.report.token) {
        return refused(UnusedMediaRefusal::StaleToken, ok);
    }
    const Kept k = std::move(kept_);
    kept_ = Kept{};
    const std::string folder = deps_.folder();
    if (k.generation != deps_.generation() || k.folder != folder ||
        k.revision != deps_.document().revision) {
        return refused(UnusedMediaRefusal::StaleToken, ok);
    }
    for (const auto& r : m.ranges) {
        if (r.second > k.report.entries.size()) return refused(UnusedMediaRefusal::BadArgument, ok);
    }
    // Scanned again: a session file written since may name a ticked file.
    const UnusedScan now = scan_now(folder);
    if (now.report.refusal != UnusedMediaRefusal::None) {
        return refused(now.report.refusal, ok, now.report.refused_file);
    }
    std::map<std::string, const MediaFile*> still;
    for (const MediaFile& f : now.files) still[f.path] = &f;
    std::vector<api::UnusedMediaEntry> picked;
    for (const auto& r : m.ranges) {
        for (uint64_t i = r.first; i < r.second; ++i) {
            const MediaFile& was = k.files[i];
            const auto it = still.find(was.path);
            if (it == still.end() || it->second->bytes != was.bytes ||
                it->second->modified_ns != was.modified_ns) {
                return refused(UnusedMediaRefusal::StaleToken, ok, was.path);
            }
            picked.push_back(k.report.entries[i]);
        }
    }
    api::UnusedMediaRemoved removed;
    const UnusedMediaRefusalInfo r = trash_.move(folder, picked, removed);
    if (r.reason != UnusedMediaRefusal::None) {
        ok = false;
        return api::encode_unused_media_refusal(r);
    }
    ok = true;
    return api::encode_unused_media_removed(removed);
}

std::string UnusedMediaService::list(bool& ok) {
    api::TrashList l;
    const std::string folder = deps_.folder();
    std::string why;
    if (!folder.empty() && !trash_.list(folder, l, why)) {
        return refused(UnusedMediaRefusal::IoError, ok, kSessionTrashDir);
    }
    ok = true;
    return api::encode_trash_list(l);
}

std::string UnusedMediaService::list_after(const UnusedMediaRefusalInfo& r, const std::string& folder,
                                           bool& ok) {
    if (r.reason != UnusedMediaRefusal::None) {
        ok = false;
        return api::encode_unused_media_refusal(r);
    }
    api::TrashList l;
    std::string why;
    if (!trash_.list(folder, l, why)) return refused(UnusedMediaRefusal::IoError, ok, kSessionTrashDir);
    ok = true;
    return api::encode_trash_list(l);
}

std::string UnusedMediaService::restore(const std::string& argument, bool& ok) {
    if (!api::is_trash_batch_name(argument)) {
        return refused(UnusedMediaRefusal::BadArgument, ok);
    }
    const UnusedMediaRefusal state = state_refusal();
    if (state != UnusedMediaRefusal::None) return refused(state, ok);
    const std::string folder = deps_.folder();
    return list_after(trash_.restore(folder, argument), folder, ok);
}

std::string UnusedMediaService::purge(const std::string& argument, bool& ok) {
    api::TrashPurge p;
    std::string why;
    if (!api::decode_trash_purge(argument, p, why) || !api::validate_trash_purge(p).empty()) {
        return refused(UnusedMediaRefusal::BadArgument, ok);
    }
    const UnusedMediaRefusal state = state_refusal();
    if (state != UnusedMediaRefusal::None) return refused(state, ok);
    const std::string folder = deps_.folder();
    return list_after(trash_.purge(folder, p.batches), folder, ok);
}

}  // namespace sonora

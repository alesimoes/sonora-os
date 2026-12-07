// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's remove unused audio and session trash (ADR-0358, protocol
// 121): the scripted entries are the scan's answer, read in pages; a remove
// moves the ranges it names into an in-memory trash batch, restore puts them
// back, purge forgets them. The refusals are the engine's, the partial rule
// of an IoError included. The fake touches no file.
#include "sonora/api/fake_engine.h"

#include <algorithm>
#include <string>
#include <utility>

#include "sonora/api/unused_media.h"
#include "sonora/model/replication.h"

namespace sonora::api::testing {

namespace {

bool refuse(std::string& text, UnusedMediaRefusal reason, std::string file = {},
            std::string batch = {}, uint64_t done = 0) {
    text = encode_unused_media_refusal(
        UnusedMediaRefusalInfo{reason, std::move(file), std::move(batch), done});
    return false;
}

}  // namespace

bool FakeEngine::is_unused_media_command(const std::string& c) {
    return c == kCommandScanUnusedMedia || c == kCommandUnusedMediaPage ||
           c == kCommandRemoveUnusedMedia || c == kCommandListSessionTrash ||
           c == kCommandRestoreTrash || c == kCommandPurgeTrash;
}

bool FakeEngine::unused_media_command(const CommandRequest& r, std::string& text) {
    if (r.command == kCommandScanUnusedMedia) return scan_unused(text);
    if (r.command == kCommandUnusedMediaPage) return unused_page(r.argument, text);
    if (r.command == kCommandListSessionTrash) {
        text = trash_list_text();
        return true;
    }
    if (mode_ == TransportState::Recording) return refuse(text, UnusedMediaRefusal::Recording);
    if (cfg_.unused_busy) return refuse(text, UnusedMediaRefusal::Busy);
    if (r.command == kCommandRemoveUnusedMedia) return remove_unused(r.argument, text);
    if (r.command == kCommandRestoreTrash) return restore_trash(r.argument, text);
    return purge_trash(r.argument, text);
}

bool FakeEngine::scan_unused(std::string& text) {
    unused_report_ = UnusedMediaReport{};
    UnusedMediaReport refused;
    if (mode_ == TransportState::Recording) {
        refused.refusal = UnusedMediaRefusal::Recording;
    } else if (cfg_.unused_busy) {
        refused.refusal = UnusedMediaRefusal::Busy;
    } else if (cfg_.unused_scan_refusal.reason != UnusedMediaRefusal::None) {
        refused.refusal = cfg_.unused_scan_refusal.reason;
        refused.refused_file = cfg_.unused_scan_refusal.file;
    }
    if (refused.refusal != UnusedMediaRefusal::None) {
        text = encode_unused_media_page(refused, 0);
        return true;
    }
    UnusedMediaReport& report = unused_report_;
    report.token = ++unused_tokens_made_;
    for (const UnusedMediaEntry& e : cfg_.unused_media) {
        if (!is_session_relative_path(e.path)) {
            ++report.unlisted;
        } else if (report.entries.size() == kMaxUnusedEntries) {
            ++report.more;
        } else {
            report.entries.push_back(e);
            report.total_bytes += e.bytes;
        }
    }
    unused_token_revision_ = document_->current().revision;
    unused_token_take_ = take_;
    text = encode_unused_media_page(report, 0);
    return true;
}

bool FakeEngine::unused_token_holds(uint64_t token) const {
    return token != 0 && token == unused_report_.token &&
           document_->current().revision == unused_token_revision_ &&
           take_ == unused_token_take_;
}

bool FakeEngine::unused_page(const std::string& argument, std::string& text) {
    UnusedMediaPageRequest q;
    if (!decode_unused_media_page_request(argument, q, text)) {
        return refuse(text, UnusedMediaRefusal::BadArgument);
    }
    if (!unused_token_holds(q.token)) return refuse(text, UnusedMediaRefusal::StaleToken);
    if (q.from > unused_report_.entries.size()) {
        return refuse(text, UnusedMediaRefusal::BadArgument, "from " + std::to_string(q.from));
    }
    text = encode_unused_media_page(unused_report_, q.from);
    return true;
}

bool FakeEngine::remove_unused(const std::string& argument, std::string& text) {
    UnusedMediaRemove remove;
    std::string why;
    if (!decode_unused_media_remove(argument, remove, why)) {
        return refuse(text, UnusedMediaRefusal::BadArgument);
    }
    if (!unused_token_holds(remove.token)) return refuse(text, UnusedMediaRefusal::StaleToken);
    if (remove.ranges.back().second > unused_report_.entries.size()) {
        return refuse(text, UnusedMediaRefusal::BadArgument,
                      "entry " + std::to_string(remove.ranges.back().second - 1));
    }
    if (trash_.size() >= kMaxTrashBatches) return refuse(text, UnusedMediaRefusal::TrashFull);
    FakeTrashBatch batch;
    batch.name = "fake-" + std::to_string(++trash_batches_made_);
    batch.created_ms = now() / 1000000;
    // One remove per scan: the folder changes, so the token is spent.
    const UnusedMediaReport report = std::move(unused_report_);
    unused_report_ = UnusedMediaReport{};
    UnusedMediaRemoved removed{batch.name, 0, 0};
    auto& media = cfg_.unused_media;
    for (const auto& range : remove.ranges) {
        for (uint64_t i = range.first; i < range.second; ++i) {
            const UnusedMediaEntry& e = report.entries[i];
            if (e.path == cfg_.unused_io_fail_path) {
                const std::string name = batch.name;
                if (!batch.entries.empty()) trash_.push_back(std::move(batch));
                return refuse(text, UnusedMediaRefusal::IoError, e.path,
                              removed.files > 0 ? name : std::string(), removed.files);
            }
            media.erase(std::find(media.begin(), media.end(), e));
            batch.entries.push_back(e);
            ++removed.files;
            removed.bytes += e.bytes;
        }
    }
    trash_.push_back(std::move(batch));
    text = encode_unused_media_removed(removed);
    return true;
}

bool FakeEngine::restore_trash(const std::string& name, std::string& text) {
    if (!is_trash_batch_name(name)) return refuse(text, UnusedMediaRefusal::BadArgument, name);
    const auto it = std::find_if(trash_.begin(), trash_.end(),
                                 [&](const FakeTrashBatch& b) { return b.name == name; });
    if (it == trash_.end()) return refuse(text, UnusedMediaRefusal::NoSuchBatch, name);
    for (const UnusedMediaEntry& e : it->entries)
        for (const UnusedMediaEntry& m : cfg_.unused_media)
            if (m.path == e.path) return refuse(text, UnusedMediaRefusal::RestoreConflict, e.path);
    unused_report_ = UnusedMediaReport{};
    uint64_t done = 0;
    while (!it->entries.empty()) {
        const UnusedMediaEntry e = it->entries.front();
        if (e.path == cfg_.unused_io_fail_path) {
            return refuse(text, UnusedMediaRefusal::IoError, e.path, name, done);
        }
        cfg_.unused_media.push_back(e);
        it->entries.erase(it->entries.begin());
        ++done;
    }
    trash_.erase(it);
    text = trash_list_text();
    return true;
}

bool FakeEngine::purge_trash(const std::string& argument, std::string& text) {
    TrashPurge purge;
    std::string why;
    if (!decode_trash_purge(argument, purge, why)) {
        return refuse(text, UnusedMediaRefusal::BadArgument);
    }
    for (const std::string& name : purge.batches) {
        if (std::none_of(trash_.begin(), trash_.end(),
                         [&](const FakeTrashBatch& b) { return b.name == name; })) {
            return refuse(text, UnusedMediaRefusal::NoSuchBatch, name);
        }
    }
    uint64_t done = 0;
    for (const std::string& name : purge.batches) {
        const auto it = std::find_if(trash_.begin(), trash_.end(),
                                     [&](const FakeTrashBatch& b) { return b.name == name; });
        while (!it->entries.empty()) {
            if (it->entries.front().path == cfg_.unused_io_fail_path) {
                return refuse(text, UnusedMediaRefusal::IoError, it->entries.front().path, name,
                              done);
            }
            it->entries.erase(it->entries.begin());
            ++done;
        }
        trash_.erase(it);
    }
    text = trash_list_text();
    return true;
}

std::string FakeEngine::trash_list_text() const {
    TrashList list;
    for (const FakeTrashBatch& b : trash_) {
        TrashBatch t{b.name, b.created_ms, b.entries.size(), 0};
        for (const UnusedMediaEntry& e : b.entries) t.bytes += e.bytes;
        list.batches.push_back(std::move(t));
    }
    return encode_trash_list(list);
}

}  // namespace sonora::api::testing

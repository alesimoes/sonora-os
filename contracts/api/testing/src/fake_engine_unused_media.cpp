// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's remove unused audio and session trash (ADR-0358, protocol
// 121): the scripted entries are the scan's answer, a remove moves them into
// an in-memory trash batch, restore puts them back, purge forgets them. The
// refusals are the engine's: recording, a stale token, a path the report
// did not list, an unknown batch. The fake touches no file.
#include "sonora/api/fake_engine.h"

#include <algorithm>
#include <string>
#include <utility>

#include "sonora/api/unused_media.h"
#include "sonora/model/replication.h"

namespace sonora::api::testing {

namespace {

std::string refusal(UnusedMediaRefusal reason, std::string file = {}) {
    return encode_unused_media_refusal(UnusedMediaRefusalInfo{reason, std::move(file)});
}

}  // namespace

bool FakeEngine::is_unused_media_command(const std::string& c) {
    return c == kCommandScanUnusedMedia || c == kCommandRemoveUnusedMedia ||
           c == kCommandListSessionTrash || c == kCommandRestoreTrash || c == kCommandPurgeTrash;
}

bool FakeEngine::unused_media_command(const CommandRequest& r, std::string& text) {
    if (r.command == kCommandScanUnusedMedia) return scan_unused(text);
    if (r.command == kCommandListSessionTrash) {
        text = trash_list_text();
        return true;
    }
    if (mode_ == TransportState::Recording) {
        text = refusal(UnusedMediaRefusal::Recording);
        return false;
    }
    if (r.command == kCommandRemoveUnusedMedia) return remove_unused(r.argument, text);
    if (r.command == kCommandRestoreTrash) return restore_trash(r.argument, text);
    return purge_trash(r.argument, text);
}

bool FakeEngine::scan_unused(std::string& text) {
    UnusedMediaReport report;
    unused_token_paths_.clear();
    if (mode_ == TransportState::Recording) {
        report.refusal = UnusedMediaRefusal::Recording;
    } else if (cfg_.unused_scan_refusal.reason != UnusedMediaRefusal::None) {
        report.refusal = cfg_.unused_scan_refusal.reason;
        report.refused_file = cfg_.unused_scan_refusal.file;
    } else {
        report.token = ++unused_token_;
        report.entries = cfg_.unused_media;
        for (const UnusedMediaEntry& e : report.entries) {
            report.total_bytes += e.bytes;
            unused_token_paths_.push_back(e.path);
        }
        unused_token_revision_ = document_->current().revision;
        unused_token_take_ = take_;
    }
    text = encode_unused_media_report(report);
    return true;
}

bool FakeEngine::remove_unused(const std::string& argument, std::string& text) {
    UnusedMediaRemove remove;
    if (!decode_unused_media_remove(argument, remove, text)) return false;
    if (remove.token != unused_token_ || unused_token_paths_.empty() ||
        document_->current().revision != unused_token_revision_ || take_ != unused_token_take_) {
        text = refusal(UnusedMediaRefusal::StaleToken);
        return false;
    }
    for (const std::string& p : remove.paths) {
        if (std::find(unused_token_paths_.begin(), unused_token_paths_.end(), p) ==
            unused_token_paths_.end()) {
            text = refusal(UnusedMediaRefusal::NotInReport, p);
            return false;
        }
    }
    FakeTrashBatch batch;
    batch.name = "batch-" + std::to_string(++trash_batches_made_);
    auto& media = cfg_.unused_media;
    for (const std::string& p : remove.paths) {
        const auto it = std::find_if(media.begin(), media.end(),
                                     [&](const UnusedMediaEntry& e) { return e.path == p; });
        batch.entries.push_back(*it);
        media.erase(it);
    }
    trash_.push_back(std::move(batch));
    // One remove per scan: the folder changed, so the token is spent.
    unused_token_paths_.clear();
    text = trash_list_text();
    return true;
}

bool FakeEngine::restore_trash(const std::string& batch, std::string& text) {
    const auto it = std::find_if(trash_.begin(), trash_.end(),
                                 [&](const FakeTrashBatch& b) { return b.name == batch; });
    if (it == trash_.end()) {
        text = refusal(UnusedMediaRefusal::NoSuchBatch, batch);
        return false;
    }
    for (const UnusedMediaEntry& e : it->entries) {
        for (const UnusedMediaEntry& m : cfg_.unused_media) {
            if (m.path == e.path) {
                text = refusal(UnusedMediaRefusal::RestoreConflict, e.path);
                return false;
            }
        }
    }
    for (UnusedMediaEntry& e : it->entries) cfg_.unused_media.push_back(std::move(e));
    trash_.erase(it);
    unused_token_paths_.clear();
    text = trash_list_text();
    return true;
}

bool FakeEngine::purge_trash(const std::string& batch, std::string& text) {
    if (batch.empty()) {
        trash_.clear();
    } else {
        const auto it = std::find_if(trash_.begin(), trash_.end(),
                                     [&](const FakeTrashBatch& b) { return b.name == batch; });
        if (it == trash_.end()) {
            text = refusal(UnusedMediaRefusal::NoSuchBatch, batch);
            return false;
        }
        trash_.erase(it);
    }
    text = trash_list_text();
    return true;
}

std::string FakeEngine::trash_list_text() const {
    TrashList list;
    for (const FakeTrashBatch& b : trash_) {
        TrashBatch t{b.name, b.entries.size(), 0};
        for (const UnusedMediaEntry& e : b.entries) t.bytes += e.bytes;
        list.batches.push_back(std::move(t));
    }
    return encode_trash_list(list);
}

}  // namespace sonora::api::testing

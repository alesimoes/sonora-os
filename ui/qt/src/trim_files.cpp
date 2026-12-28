// SPDX-License-Identifier: GPL-3.0-or-later
#include "trim_files.h"

namespace sonora::ui {
namespace {

// What a refusal calls the file: a trim panel's slots hold targets.
std::string noun(const std::string& slot) { return slot == "kit" ? "kit" : "target file"; }

}  // namespace

void TrimFiles::request(uint64_t insert) {
    if (insert == 0 || asked_.count(insert) != 0) return;
    if (!link_.available || !link_.available() || !link_.send) return;
    asked_.insert(insert);
    const uint64_t seq = link_.send(api::kCommandPluginFileGet, std::to_string(insert));
    pending_[seq] = {false, insert};
}

bool TrimFiles::choose(uint64_t insert, const std::string& slot_id, const std::string& path) {
    if (!visible(insert, slot_id)) {
        held("The " + noun(slot_id) + " cannot be set: this engine does not offer it for this plug-in.");
        return false;
    }
    api::PluginFileSet m;
    m.insert = insert;
    m.slot = slot_id;
    m.path = path;
    const std::string why = api::validate_plugin_file_set(m);
    if (!why.empty()) {
        refused(insert, "The " + noun(slot_id) + " was not set: " + why);
        return false;
    }
    if (!path.empty() && !api::is_absolute_file_path(path)) {
        refused(insert, "The " + noun(slot_id) + " was not set: the path is not absolute.");
        return false;
    }
    errors_.erase(insert);
    const uint64_t seq = link_.send(api::kCommandPluginFileSet, api::encode_plugin_file_set(m));
    pending_[seq] = {true, insert};
    return true;
}

bool TrimFiles::on_reply(uint64_t seq, bool ok, const std::string& message) {
    const auto it = pending_.find(seq);
    if (it == pending_.end()) return false;
    const Pending p = it->second;
    pending_.erase(it);
    if (!ok) {
        if (p.set) {
            // The slot keeps what it had; the engine's words, held.
            refused(p.insert, message.empty() ? std::string("The engine refused the target file.") : message);
        } else {
            // No get (an older engine) or no such insert: no button.
            known_.erase(p.insert);
            changed_ = true;
        }
        return true;
    }
    api::InsertInfo info;
    std::string why;
    if (!api::decode_insert_info(message, info, why) || info.insert != p.insert) {
        known_.erase(p.insert);
        changed_ = true;
        if (p.set) refused(p.insert, "The engine's answer about the target file could not be read: " + why);
        return true;
    }
    if (p.set) errors_.erase(p.insert);
    known_[p.insert] = std::move(info);
    changed_ = true;
    return true;
}

void TrimFiles::reset() {
    known_.clear();
    asked_.clear();
    pending_.clear();
    errors_.clear();
    changed_ = true;
}

const api::PluginFileSlotInfo* TrimFiles::slot(uint64_t insert, const std::string& id) const {
    const auto it = known_.find(insert);
    if (it == known_.end()) return nullptr;
    for (const api::PluginFileSlotInfo& s : it->second.files)
        if (s.id == id) return &s;
    return nullptr;
}

bool TrimFiles::busy(uint64_t insert) const {
    for (const auto& kv : pending_)
        if (kv.second.set && kv.second.insert == insert) return true;
    return false;
}

bool TrimFiles::take_changed() {
    const bool c = changed_;
    changed_ = false;
    return c;
}

}  // namespace sonora::ui

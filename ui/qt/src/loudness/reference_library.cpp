// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/reference_library.h"

#include <filesystem>
#include <utility>

namespace sonora::ui {

ReferenceLibrary::ReferenceLibrary(Hooks hooks) : hooks_(std::move(hooks)) {}

bool ReferenceLibrary::add(const std::string& path, std::string& why) {
    if (hooks_.recording && hooks_.recording()) {
        why = "Not while recording. Stop the take, then add the reference.";
        return false;
    }
    if (path.empty()) {
        why = "No file was given.";
        return false;
    }
    if (entries_.size() >= kMaxReferences) {
        why = "There are already 8 references. Remove one first.";
        return false;
    }
    for (const ReferenceEntry& e : entries_) {
        if (e.path == path) {
            why = "That file is already in the list.";
            return false;
        }
    }
    ReferenceEntry e;
    e.id = next_id_++;
    e.path = path;
    e.name = std::filesystem::u8path(path).filename().u8string();
    entries_.push_back(e);
    start(entries_.back());
    return true;
}

bool ReferenceLibrary::remove(std::size_t index) {
    if (index >= entries_.size()) return false;
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool ReferenceLibrary::set_enabled(std::size_t index, bool enabled) {
    if (index >= entries_.size()) return false;
    entries_[index].enabled = enabled;
    return true;
}

void ReferenceLibrary::replace(std::vector<ReferenceEntry> stored) {
    entries_.clear();
    for (ReferenceEntry& e : stored) {
        if (entries_.size() >= kMaxReferences) break;
        e.id = next_id_++;
        const bool there = !hooks_.exists || hooks_.exists(e.path);
        if (e.has_curve()) e.status = there ? ReferenceEntry::Status::Ok : ReferenceEntry::Status::Missing;
        entries_.push_back(std::move(e));
        if (entries_.back().status == ReferenceEntry::Status::Analysing) start(entries_.back());
    }
}

void ReferenceLibrary::start(const ReferenceEntry& entry) {
    hooks_.runner->run([inbox = inbox_, analyse = hooks_.analyse, id = entry.id,
                        path = entry.path](const std::atomic<bool>& cancel) {
        Done done{id, analyse(path, cancel)};
        std::lock_guard<std::mutex> lock(inbox->mutex);
        inbox->done.push_back(std::move(done));
    });
}

bool ReferenceLibrary::poll() {
    std::vector<Done> done;
    {
        std::lock_guard<std::mutex> lock(inbox_->mutex);
        done.swap(inbox_->done);
    }
    bool changed = false;
    for (const Done& d : done) {
        for (ReferenceEntry& e : entries_) {
            if (e.id != d.id) continue;   // removed while it ran: nothing to do
            changed = true;
            if (!d.result.ok) {
                e.status = ReferenceEntry::Status::Refused;
                e.error = d.result.error;
                continue;
            }
            e.status = ReferenceEntry::Status::Ok;
            e.sample_rate = d.result.sample_rate;
            e.length_s = d.result.length_s;
            e.db = d.result.db;
        }
    }
    return changed;
}

bool ReferenceLibrary::pending() const {
    for (const ReferenceEntry& e : entries_) {
        if (e.status == ReferenceEntry::Status::Analysing) return true;
    }
    return false;
}

std::vector<spectral_match::Curve> ReferenceLibrary::enabled_curves() const {
    std::vector<spectral_match::Curve> curves;
    for (const ReferenceEntry& e : entries_) {
        if (e.enabled && e.has_curve()) curves.push_back(e.db);
    }
    return curves;
}

}  // namespace sonora::ui

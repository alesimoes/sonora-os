// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/editor_service/hosted_editor_service.h"

#include <iterator>
#include <utility>

namespace sonora::editor_service {

namespace {

bool showing(EditorState s) { return s == EditorState::Opening || s == EditorState::Open; }

}  // namespace

EditorStatus HostedEditorService::open(TrackIndex track, SlotIndex slot) {
    std::string why;
    request_open(track, slot, why);
    return status(track, slot);
}

bool HostedEditorService::request_open(TrackIndex track, SlotIndex slot, std::string& why) {
    const InsertId insert = host_.insert_at(track, slot);
    if (insert == 0) {
        why = "there is no plug-in in that insert slot";
        return false;
    }
    Entry& e = entries_[insert];
    e.track = track;
    e.slot = slot;
    if (e.status.state == EditorState::Opening) return true;  // the open in flight brings it
    if (e.status.state == EditorState::Closed && e.close_wanted) {
        // Given up on while Opening and asked for again before the host
        // answered: the open in flight is the one wanted after all.
        e.close_wanted = false;
        set(insert, e, EditorStatus{EditorState::Opening, {}});
        return true;
    }
    std::string refused;
    const EditorHost::Sent sent = host_.send_open(insert, refused);
    if (e.status.state == EditorState::Open) {
        // The host raises the window it has and answers EditorFailed.
        if (sent.request != 0) {
            requests_[sent.request] = Pending{insert, true};
            ++raises_;
        }
        return true;
    }
    if (sent.request == 0) {
        set(insert, e, EditorStatus{EditorState::Failed, refused});
        return true;
    }
    requests_[sent.request] = Pending{insert, false};
    e.host = sent.host;
    set(insert, e, EditorStatus{EditorState::Opening, {}});
    return true;
}

void HostedEditorService::close(TrackIndex track, SlotIndex slot) {
    const InsertId insert = host_.insert_at(track, slot);
    const auto it = entries_.find(insert);
    if (insert == 0 || it == entries_.end()) return;
    Entry& e = it->second;
    if (e.status.state == EditorState::Open) {
        host_.send_close(insert);
        ++e.closes_pending;
    } else if (e.status.state == EditorState::Opening) {
        e.close_wanted = true;
    } else {
        return;  // Closed or Failed: ignored (decision 5)
    }
    set(insert, e, EditorStatus{});
}

EditorStatus HostedEditorService::status(TrackIndex track, SlotIndex slot) const {
    const auto it = entries_.find(host_.insert_at(track, slot));
    return it == entries_.end() ? EditorStatus{} : it->second.status;
}

void HostedEditorService::opened(std::uint32_t request) {
    const auto r = requests_.find(request);
    if (r == requests_.end()) return;
    const Pending p = r->second;
    requests_.erase(r);
    const auto it = entries_.find(p.insert);
    if (it == entries_.end()) return;
    Entry& e = it->second;
    if (e.close_wanted) {
        e.close_wanted = false;
        host_.send_close(p.insert);
        ++e.closes_pending;
    } else if (e.status.state == EditorState::Opening) {
        set(p.insert, e, EditorStatus{EditorState::Open, {}});
    } else if (p.raise && e.status.state == EditorState::Closed && e.closes_pending == 0) {
        // The window closed before the raise reached the host, which opened
        // a new one for it.
        set(p.insert, e, EditorStatus{EditorState::Open, {}});
    }
}

void HostedEditorService::failed(std::uint32_t request, const std::string& text) {
    const auto r = requests_.find(request);
    if (r == requests_.end()) return;
    const Pending p = r->second;
    requests_.erase(r);
    const auto it = entries_.find(p.insert);
    if (it == entries_.end() || p.raise) return;  // a raise's EditorFailed is the raise
    Entry& e = it->second;
    if (e.close_wanted) {
        e.close_wanted = false;  // nothing opened, so nothing to close
        prune(p.insert);
        return;
    }
    if (e.status.state == EditorState::Opening) set(p.insert, e, EditorStatus{EditorState::Failed, text});
}

void HostedEditorService::closed(InsertId insert, const std::string& why) {
    const auto it = entries_.find(insert);
    if (it == entries_.end()) return;
    Entry& e = it->second;
    if (e.closes_pending > 0) {
        --e.closes_pending;
        prune(insert);
        return;
    }
    if (e.status.state == EditorState::Open) set(insert, e, EditorStatus{EditorState::Closed, why});
    prune(insert);
}

void HostedEditorService::host_gone(HostKey host, const std::string& why) {
    std::vector<InsertId> gone;
    for (auto& [insert, e] : entries_)
        if (e.host == host) gone.push_back(insert);
    for (const InsertId insert : gone) {
        Entry& e = entries_[insert];
        forget_requests(insert);
        e.close_wanted = false;
        e.closes_pending = 0;
        e.host = 0;
        if (showing(e.status.state)) set(insert, e, EditorStatus{EditorState::Closed, why});
        prune(insert);
    }
}

void HostedEditorService::document_changed() {
    std::vector<InsertId> left, moved;
    for (auto& [insert, e] : entries_) {
        TrackIndex track = 0;
        SlotIndex slot = 0;
        if (!host_.locate(insert, track, slot)) {
            left.push_back(insert);
        } else if (track != e.track || slot != e.slot) {
            e.track = track;
            e.slot = slot;
            moved.push_back(insert);
        }
    }
    for (const InsertId insert : moved) {
        const Entry& e = entries_[insert];
        if (e.status.state != EditorState::Closed) report(insert, e);
    }
    for (const InsertId insert : left) {
        Entry& e = entries_[insert];
        // Its chain is rebuilt without it, so its host goes; the window is
        // closed now rather than when that host stops.
        if (e.status.state == EditorState::Open) host_.send_close(insert);
        forget_requests(insert);
        const bool said = e.status.state != EditorState::Closed;
        e.status = EditorStatus{EditorState::Closed, "the insert left the chain"};
        if (said) report(insert, e);
        entries_.erase(insert);
    }
}

void HostedEditorService::session_opened(const std::string& why) {
    std::map<InsertId, Entry> old;
    old.swap(entries_);
    requests_.clear();
    for (auto& [insert, e] : old) {
        if (e.status.state == EditorState::Closed) continue;
        e.status = EditorStatus{EditorState::Closed, why};
        report(insert, e);
    }
}

std::vector<HostedEditorService::Standing> HostedEditorService::standing() const {
    std::vector<Standing> out;
    for (const auto& [insert, e] : entries_)
        if (e.status.state != EditorState::Closed) out.push_back(Standing{insert, e.track, e.slot, e.status});
    return out;
}

void HostedEditorService::set(InsertId insert, Entry& e, EditorStatus next) {
    if (e.status == next) return;
    e.status = std::move(next);
    report(insert, e);
}

void HostedEditorService::report(InsertId insert, const Entry& e) {
    if (listener_) listener_(e.track, e.slot, e.status);
    if (insert_listener_) insert_listener_(insert, e.track, e.slot, e.status);
}

void HostedEditorService::forget_requests(InsertId insert) {
    for (auto r = requests_.begin(); r != requests_.end();)
        r = r->second.insert == insert ? requests_.erase(r) : std::next(r);
}

void HostedEditorService::prune(InsertId insert) {
    const auto it = entries_.find(insert);
    if (it == entries_.end()) return;
    const Entry& e = it->second;
    if (e.status.state != EditorState::Closed || e.close_wanted || e.closes_pending > 0) return;
    for (const auto& [request, p] : requests_)
        if (p.insert == insert) return;
    entries_.erase(it);
}

}  // namespace sonora::editor_service

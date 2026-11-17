// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's plug-in editors (ADR-0088, protocol 73): the engine's rules
// with no host behind them. One editor per insert, a second open raises it;
// a scripted failure carries its reason; a host that stops, an insert that
// leaves the document and a session opened each close what they held.
#include "sonora/api/fake_engine.h"

#include <utility>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/replication.h"

namespace sonora::api::testing {

namespace {

// The insert at an address of the document, or null.
const model::Insert* insert_at(const model::Snapshot& doc, const PluginEditorAddress& at) {
    const auto& tracks = doc.edit->tracks;
    if (at.track >= tracks.size()) return nullptr;
    for (const model::Insert& in : tracks[at.track]->inserts)
        if (in.slot == at.slot) return &in;
    return nullptr;
}

// Where `insert` is now; false when the document no longer has it.
bool locate(const model::Snapshot& doc, uint64_t insert, PluginEditorAddress& at) {
    const auto& tracks = doc.edit->tracks;
    for (std::size_t t = 0; t < tracks.size(); ++t) {
        for (const model::Insert& in : tracks[t]->inserts) {
            if (in.id != insert) continue;
            at.track = static_cast<uint32_t>(t);
            at.slot = in.slot;
            return true;
        }
    }
    return false;
}

}  // namespace

void FakeEngine::script_editor_open_failure(uint64_t insert, std::string reason) {
    editor_failures_[insert] = std::move(reason);
}

void FakeEngine::hold_editor_open(uint64_t insert) { editor_holds_.insert(insert); }

void FakeEngine::finish_editor_open(uint64_t insert) {
    const auto it = editors_.find(insert);
    if (it == editors_.end() || it->second.state.state != PluginEditorStatus::Opening) return;
    set_editor(insert, it->second.state.at, PluginEditorStatus::Open, {});
}

void FakeEngine::script_editor_host_stopped(uint32_t track, const std::string& why) {
    std::vector<std::pair<uint64_t, PluginEditorAddress>> closing;
    for (const auto& [insert, ed] : editors_)
        if (ed.state.at.track == track && ed.state.state != PluginEditorStatus::Failed)
            closing.emplace_back(insert, ed.state.at);
    for (const auto& [insert, at] : closing) set_editor(insert, at, PluginEditorStatus::Closed, why);
}

PluginEditorStatus FakeEngine::editor_status(uint64_t insert) const {
    const auto it = editors_.find(insert);
    return it == editors_.end() ? PluginEditorStatus::Closed : it->second.state.state;
}

bool FakeEngine::editor_command(const CommandRequest& r, std::string& why) {
    PluginEditorAddress at;
    if (!parse_plugin_editor_address(r.target, r.argument, at, why)) return false;
    const model::Insert* in = insert_at(document_->current(), at);
    if (in == nullptr) {
        why = "there is no plug-in in that insert slot";
        return false;
    }
    const auto it = editors_.find(in->id);
    const PluginEditorStatus now = it == editors_.end() ? PluginEditorStatus::Closed : it->second.state.state;
    if (r.command == kCommandClosePluginEditor) {
        // Closing what is not open is ignored, as the host ignores it.
        if (now == PluginEditorStatus::Opening || now == PluginEditorStatus::Open)
            set_editor(in->id, at, PluginEditorStatus::Closed, {});
        return true;
    }
    if (now == PluginEditorStatus::Opening || now == PluginEditorStatus::Open) {
        ++editor_raises_;
        return true;
    }
    // No host is asked for an inactive insert: Failed with why, so the
    // interface offers the generic editor, as the engine does.
    const auto failure = editor_failures_.find(in->id);
    if (!in->active) {
        set_editor(in->id, at, PluginEditorStatus::Failed,
                   "the plug-in is not running: the insert is inactive");
    } else if (failure != editor_failures_.end()) {
        std::string reason = std::move(failure->second);
        editor_failures_.erase(failure);
        set_editor(in->id, at, PluginEditorStatus::Failed, std::move(reason));
    } else if (editor_holds_.erase(in->id) > 0) {
        set_editor(in->id, at, PluginEditorStatus::Opening, {});
    } else {
        set_editor(in->id, at, PluginEditorStatus::Open, {});
    }
    return true;
}

void FakeEngine::set_editor(uint64_t insert, const PluginEditorAddress& at, PluginEditorStatus state,
                            std::string reason) {
    PluginEditorState s;
    s.at = at;
    s.insert = insert;
    s.state = state;
    s.reason = std::move(reason);
    const auto it = editors_.find(insert);
    if (it != editors_.end() && it->second.state.state == s.state && it->second.state.reason == s.reason &&
        it->second.state.at.track == at.track && it->second.state.at.slot == at.slot)
        return;
    if (it == editors_.end() && state == PluginEditorStatus::Closed) return;
    const EngineEvent e = to_event(s);
    if (state == PluginEditorStatus::Closed) {
        editors_.erase(insert);
    } else {
        FakeEditor& ed = editors_[insert];
        ed.state = s;
        ed.event.clear();
        wire::encode(e, ed.event);
    }
    post_event(e);
}

void FakeEngine::follow_editors(bool opened) {
    if (opened) {
        editor_failures_.clear();
        editor_holds_.clear();
    }
    std::vector<std::pair<uint64_t, PluginEditorAddress>> gone;
    for (const auto& [insert, ed] : editors_) {
        PluginEditorAddress at;
        if (opened || !locate(document_->current(), insert, at)) gone.emplace_back(insert, ed.state.at);
    }
    for (const auto& [insert, at] : gone)
        set_editor(insert, at, PluginEditorStatus::Closed,
                   opened ? "another session was opened" : "the insert left the chain");
}

void FakeEngine::replay_editors() {
    for (const auto& [insert, ed] : editors_) queue(outbound_, ed.event);
}

}  // namespace sonora::api::testing

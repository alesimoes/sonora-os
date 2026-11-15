// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_editor_controller.h"

#include <iterator>
#include <utility>

namespace sonora::ui {

using api::PluginEditorStatus;

InsertEditorController::InsertEditorController(InsertController& inserts, Sender send, Capability available)
    : inserts_(inserts), send_(std::move(send)), available_(std::move(available)) {}

bool InsertEditorController::send(const char* command, int track, int slot, std::string& why) {
    if (!available_ || !available_()) {
        why = "this engine does not open plug-in editors; use the controls below";
        return false;
    }
    if (!inserts_.slot(track, slot).present) {
        why = "insert " + slot_letter(slot) + " is empty";
        return false;
    }
    CommandContext ctx;
    ctx.target = track;
    ctx.argument = std::to_string(slot);
    send_(command, ctx);
    return true;
}

bool InsertEditorController::open(int track, int slot, std::string& why) {
    return send(api::kCommandOpenPluginEditor, track, slot, why);
}

bool InsertEditorController::close(int track, int slot, std::string& why) {
    return send(api::kCommandClosePluginEditor, track, slot, why);
}

bool InsertEditorController::toggle(int track, int slot, std::string& why) {
    const PluginEditorStatus s = view(track, slot).state;
    const bool showing = s == PluginEditorStatus::Opening || s == PluginEditorStatus::Open;
    return showing ? close(track, slot, why) : open(track, slot, why);
}

bool InsertEditorController::on_event(const EngineEvent& e) {
    if (e.kind != EngineEventKind::PluginEditor || e.insert == kNoId) return false;
    if (e.flags > api::kLastPluginEditorStatus) return false;
    const auto state = static_cast<PluginEditorStatus>(e.flags);
    if (state == PluginEditorStatus::Closed && e.text.empty()) return editors_.erase(e.insert) > 0;
    Held next;
    next.state = state;
    next.reason = e.text;
    const auto it = editors_.find(e.insert);
    if (it != editors_.end() && it->second.state == next.state && it->second.reason == next.reason) return false;
    editors_[e.insert] = std::move(next);
    return true;
}

EditorView InsertEditorController::view(int track, int slot) const {
    EditorView v;
    const SlotView s = inserts_.slot(track, slot);
    if (!s.present) return v;
    v.available = available_ && available_();
    const auto it = editors_.find(s.insert);
    if (it == editors_.end()) return v;
    const Held& h = it->second;
    v.state = h.state;
    switch (h.state) {
        case PluginEditorStatus::Opening:
            v.banner = EditorBanner::Opening;
            v.text = "Opening " + s.name + "'s own editor in its window";
            break;
        case PluginEditorStatus::Open:
            v.banner = EditorBanner::Open;
            v.text = s.name + "'s own editor is open in its window; press Editor again to close it";
            break;
        case PluginEditorStatus::Failed:
            v.offer_generic = true;
            if (h.dismissed) break;
            v.banner = EditorBanner::Unsupported;
            v.text = s.name + "'s own editor cannot open: " + h.reason + ". Its controls are below.";
            break;
        case PluginEditorStatus::Closed:
            if (h.dismissed) break;
            v.banner = EditorBanner::Closed;
            v.text = s.name + "'s editor closed: " + h.reason + ".";
            break;
    }
    return v;
}

bool InsertEditorController::dismiss(int track, int slot) {
    const SlotView s = inserts_.slot(track, slot);
    const auto it = editors_.find(s.insert);
    if (!s.present || it == editors_.end() || it->second.dismissed) return false;
    const PluginEditorStatus st = it->second.state;
    if (st != PluginEditorStatus::Failed && st != PluginEditorStatus::Closed) return false;
    it->second.dismissed = true;
    return true;
}

void InsertEditorController::prune() {
    for (auto it = editors_.begin(); it != editors_.end();) {
        int track = 0, slot = 0;
        it = inserts_.locate(it->first, track, slot) ? std::next(it) : editors_.erase(it);
    }
}

}  // namespace sonora::ui

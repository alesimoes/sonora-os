// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plugin_editors.h"

#include <utility>

#include "sonora/api/plugin_editor.h"
#include "sonora/plugin_hosting.h"

namespace sonora {

namespace es = editor_service;

static_assert(static_cast<uint32_t>(api::PluginEditorStatus::Closed) == static_cast<uint32_t>(es::EditorState::Closed) &&
                  static_cast<uint32_t>(api::PluginEditorStatus::Opening) ==
                      static_cast<uint32_t>(es::EditorState::Opening) &&
                  static_cast<uint32_t>(api::PluginEditorStatus::Open) == static_cast<uint32_t>(es::EditorState::Open) &&
                  static_cast<uint32_t>(api::PluginEditorStatus::Failed) ==
                      static_cast<uint32_t>(es::EditorState::Failed),
              "the wire's editor states are the service's");

namespace {

api::EngineEvent editor_event(es::InsertId insert, es::TrackIndex track, es::SlotIndex slot,
                              const es::EditorStatus& status) {
    api::PluginEditorState s;
    s.at = {track, slot};
    s.insert = insert;
    s.state = static_cast<api::PluginEditorStatus>(status.state);
    s.reason = status.reason;
    return api::to_event(s);
}

}  // namespace

PluginEditors::PluginEditors(PluginHosting& hosting) : hosting_(hosting), service_(*this) {
    service_.set_insert_listener(
        [this](es::InsertId insert, es::TrackIndex track, es::SlotIndex slot, const es::EditorStatus& status) {
            events_.push_back(editor_event(insert, track, slot, status));
        });
    hosting_.set_editor_link(this);
}

PluginEditors::~PluginEditors() { hosting_.set_editor_link(nullptr); }

bool PluginEditors::open(int32_t target, const std::string& argument, std::string& why) {
    api::PluginEditorAddress at;
    if (!api::parse_plugin_editor_address(target, argument, at, why)) return false;
    return service_.request_open(at.track, at.slot, why);
}

bool PluginEditors::close(int32_t target, const std::string& argument, std::string& why) {
    api::PluginEditorAddress at;
    if (!api::parse_plugin_editor_address(target, argument, at, why)) return false;
    if (insert_at(at.track, at.slot) == 0) {
        why = "there is no plug-in in that insert slot";
        return false;
    }
    service_.close(at.track, at.slot);
    return true;
}

std::vector<api::EngineEvent> PluginEditors::take_events() {
    std::vector<api::EngineEvent> out;
    out.swap(events_);
    return out;
}

std::vector<api::EngineEvent> PluginEditors::standing() const {
    std::vector<api::EngineEvent> out;
    for (const es::HostedEditorService::Standing& s : service_.standing())
        out.push_back(editor_event(s.insert, s.track, s.slot, s.status));
    return out;
}

void PluginEditors::close_all(const std::string& why) { service_.session_opened(why); }

void PluginEditors::editor_document(const model::Snapshot& doc, bool opened) {
    doc_ = doc;
    if (opened) {
        service_.session_opened("another session was opened");
    } else {
        service_.document_changed();
    }
}

void PluginEditors::editor_opened(uint32_t request) { service_.opened(request); }

void PluginEditors::editor_failed(uint32_t request, const std::string& text) { service_.failed(request, text); }

void PluginEditors::editor_closed(model::Id insert, const std::string& why) { service_.closed(insert, why); }

void PluginEditors::editor_host_gone(model::Id track, const std::string& why) { service_.host_gone(track, why); }

es::InsertId PluginEditors::insert_at(es::TrackIndex track, es::SlotIndex slot) const {
    if (!doc_.edit || track >= doc_.edit->tracks.size()) return 0;
    for (const model::Insert& in : doc_.edit->tracks[track]->inserts)
        if (in.slot == slot) return in.id;
    return 0;
}

bool PluginEditors::locate(es::InsertId insert, es::TrackIndex& track, es::SlotIndex& slot) const {
    if (!doc_.edit) return false;
    const auto& tracks = doc_.edit->tracks;
    for (std::size_t t = 0; t < tracks.size(); ++t) {
        for (const model::Insert& in : tracks[t]->inserts) {
            if (in.id != insert) continue;
            track = static_cast<es::TrackIndex>(t);
            slot = in.slot;
            return true;
        }
    }
    return false;
}

PluginEditors::Sent PluginEditors::send_open(es::InsertId insert, std::string& why) {
    model::Id track = 0;
    const uint32_t request = hosting_.open_editor(insert, track, why);
    return Sent{request, track};
}

void PluginEditors::send_close(es::InsertId insert) { hosting_.close_editor(insert); }

}  // namespace sonora

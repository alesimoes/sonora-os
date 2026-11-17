// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's plug-in editor service (ADR-0088, amendment of 2026-11-15):
// HostedEditorService (engine/editor_service) given the document and the
// hosts PluginHosting runs. It turns plugin.editor.open and .close into
// OpenEditor and CloseEditor for the host of the insert, and every change of
// an editor into a PluginEditor event for every client.
//
// Lives beside PluginHosting on the control thread and goes before it: it
// sets itself as the hosting's editor link and clears it when destroyed.
// Never waits, never on the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/editor_service/hosted_editor_service.h"
#include "sonora/model/model.h"
#include "sonora/plugin_editor_link.h"

namespace sonora {

class PluginHosting;

class PluginEditors final : public PluginEditorLink, private editor_service::EditorHost {
public:
    explicit PluginEditors(PluginHosting& hosting);
    ~PluginEditors() override;
    PluginEditors(const PluginEditors&) = delete;
    PluginEditors& operator=(const PluginEditors&) = delete;

    // The commands' handlers: the target and argument as the registry gives
    // them. False, with `why`, for an address the contract refuses or an
    // empty slot; an insert that cannot show its editor is a Failed event.
    bool open(int32_t target, const std::string& argument, std::string& why);
    bool close(int32_t target, const std::string& argument, std::string& why);

    // PluginEditor events since the last call, in the order they happened.
    std::vector<api::EngineEvent> take_events();
    // One event per editor that is not Closed, for a client attaching now.
    std::vector<api::EngineEvent> standing() const;
    // Every editor Closed with `why` (the hosts are about to go: a backend
    // deactivated, the engine stopping); its events follow in take_events().
    void close_all(const std::string& why);

    const editor_service::HostedEditorService& service() const { return service_; }

    // PluginEditorLink
    void editor_document(const model::Snapshot& doc, bool opened) override;
    void editor_opened(uint32_t request) override;
    void editor_failed(uint32_t request, const std::string& text) override;
    void editor_closed(model::Id insert, const std::string& why) override;
    void editor_host_gone(model::Id track, const std::string& why) override;

private:
    // EditorHost, over the document last shown and the hosting.
    editor_service::InsertId insert_at(editor_service::TrackIndex track,
                                       editor_service::SlotIndex slot) const override;
    bool locate(editor_service::InsertId insert, editor_service::TrackIndex& track,
                editor_service::SlotIndex& slot) const override;
    Sent send_open(editor_service::InsertId insert, std::string& why) override;
    void send_close(editor_service::InsertId insert) override;

    PluginHosting& hosting_;
    model::Snapshot doc_;
    editor_service::HostedEditorService service_;
    std::vector<api::EngineEvent> events_;
};

}  // namespace sonora

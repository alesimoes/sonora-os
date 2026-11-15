// SPDX-License-Identifier: GPL-3.0-or-later
//
// What PluginHosting tells the editor service (ADR-0088, amendment of
// 2026-11-15, item 4): the running host's editor replies, mapped to inserts,
// and every moment a track's host stops being the one its editors were
// opened on. PluginEditors (plugin_editors.h) implements it; PluginHosting
// holds a pointer that its owner sets and clears. Control thread only.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/model/model.h"

namespace sonora {

class PluginEditorLink {
public:
    virtual ~PluginEditorLink() = default;

    // PluginHosting::show() was given a document; `opened`: a session opened.
    // Called first, before any chain of the new document is touched.
    virtual void editor_document(const model::Snapshot& doc, bool opened) = 0;
    // The running host answered an OpenEditor.
    virtual void editor_opened(uint32_t request) = 0;
    virtual void editor_failed(uint32_t request, const std::string& text) = 0;
    // The running host closed the editor of `insert`: asked, by the
    // operator, or stopping (`why` then says so).
    virtual void editor_closed(model::Id insert, const std::string& why) = 0;
    // The host the chain on `track` ran its editors on is gone: crashed,
    // stopped, restarting, replaced by an edit, or the chain dropped.
    virtual void editor_host_gone(model::Id track, const std::string& why) = 0;
};

}  // namespace sonora

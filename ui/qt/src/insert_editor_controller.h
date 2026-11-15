// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's own editor from an insert slot (ADR-0088, amendment of
// 2026-11-15, item 5), without the window: the panel's Editor button sends
// plugin.editor.open or .close for the slot, and the engine's PluginEditor
// events say what became of it. No Qt, so test_insert_editor checks it on
// FakeEngine by calling it.
//
// The interface keeps no editor state of its own beyond the last event per
// insert (ADR-0088, Consequences): the window is the plug-in host's, and
// only the engine knows whether it is open. Events are kept by insert id, so
// a track reorder or an insert moved never shows one slot's state on another.
//
// What the banner says, and for how long:
//   Opening      while the host opens the window
//   Open         while it is open; the button again brings it to the front
//   Unsupported  Failed: the host's reason, and the generic controls stay
//                below it in the panel (never a blank window)
//   Closed       a Closed the engine caused (the host stopped or crashed,
//                the chain was rebuilt): its reason
// Unsupported and Closed are held until the next state or until dismissed:
// a refusal the operator must see is not a status line that fades.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "engine_adapter.h"
#include "insert_controller.h"
#include "sonora/api/plugin_editor.h"

namespace sonora::ui {

enum class EditorBanner { None, Opening, Open, Unsupported, Closed };

struct EditorView {
    // The engine opens editors (Hello's plugin.editor) and the slot holds a
    // plug-in: the Editor button is offered.
    bool available = false;
    api::PluginEditorStatus state = api::PluginEditorStatus::Closed;
    EditorBanner banner = EditorBanner::None;
    std::string text;
    // The plug-in's own editor cannot open: the generic one stands in.
    bool offer_generic = false;
};

class InsertEditorController {
public:
    // Sends an Engine-domain command (EngineAdapter::send).
    using Sender = std::function<uint64_t(const std::string& command, const CommandContext& ctx)>;
    // Whether the engine announced plugin.editor; asked at each use, as a
    // reconnected engine may be another build.
    using Capability = std::function<bool()>;

    InsertEditorController(InsertController& inserts, Sender send, Capability available);

    // False, with `why`, for an empty slot or an engine without editors.
    bool open(int track, int slot, std::string& why);
    bool close(int track, int slot, std::string& why);
    // The panel's button: open, or close what is Opening or Open.
    bool toggle(int track, int slot, std::string& why);

    // A PluginEditor event; true when anything shown changed. Others are
    // ignored.
    bool on_event(const EngineEvent& e);
    EditorView view(int track, int slot) const;
    // Puts a held banner of the slot's insert away.
    bool dismiss(int track, int slot);
    // A new connection: what stood is replayed by the engine, so the old
    // states go first.
    void reset() { editors_.clear(); }
    // Forgets inserts the document no longer has.
    void prune();

private:
    struct Held {
        api::PluginEditorStatus state = api::PluginEditorStatus::Closed;
        std::string reason;
        bool dismissed = false;
    };
    bool send(const char* command, int track, int slot, std::string& why);

    InsertController& inserts_;
    Sender send_;
    Capability available_;
    std::map<model::Id, Held> editors_;
};

}  // namespace sonora::ui

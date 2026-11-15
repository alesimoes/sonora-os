// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in's own editor on the wire (ADR-0088, amendment of 2026-11-15;
// protocol 73). The interface names an insert by where it is; the engine
// finds the host that runs it and asks that host to open or close the
// plug-in's window. The interface never talks to a host.
//
//   Command  "plugin.editor.open"   target: the track's index in the edit
//                                   (EditState::tracks); argument: the slot,
//                                   "0" to "9" (A to J), and nothing else
//   Command  "plugin.editor.close"  the same
//   Event    EventKind::PluginEditor, on every change of an insert's editor,
//            to every client:
//              track  = the track's index when the state changed
//              frame  = the slot
//              insert = the insert's model id, which a client keys by: a
//                       track reorder moves the index, not the id
//              flags  = PluginEditorStatus
//              text   = Failed: the host's reason, unchanged. Closed: why
//                       the engine closed it (its host stopped or was
//                       replaced, the insert left the chain); empty when the
//                       operator or a close command closed it. Empty for
//                       Opening and Open.
//            Every state but Closed stands per insert, and a client that
//            attaches later is sent those; Closed withdraws it. A session
//            opened closes every editor of the last one.
//   Capability "plugin.editor" in Hello::capabilities.
//
// One editor per insert: an open of an editor that is Opening or Open raises
// the window and changes nothing. The reply refuses only an address the
// contract does not take or an empty slot; the outcome is the event, and an
// insert whose editor cannot open (inactive, not running, its host
// restarting, an LV2 UI, no display) is Failed with the reason, so the
// interface shows it and offers the generic editor.
//
// No parent window token: editors are parentless toplevels on the appliance
// and under WSLg (ADR-0088 decision 4), so an argument with more than the
// slot is refused rather than silently ignored.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/messages.h"
#include "sonora/api/state_block.h"

namespace sonora::api {

inline constexpr const char* kCapabilityPluginEditor = "plugin.editor";
inline constexpr const char* kCommandOpenPluginEditor = "plugin.editor.open";
inline constexpr const char* kCommandClosePluginEditor = "plugin.editor.close";

// Append-only. The numbers are engine/editor_service's EditorState's.
enum class PluginEditorStatus : uint32_t { Closed = 0, Opening = 1, Open = 2, Failed = 3 };
inline constexpr uint32_t kLastPluginEditorStatus = static_cast<uint32_t>(PluginEditorStatus::Failed);

// Where an insert is, as the interface shows it.
struct PluginEditorAddress {
    // A strip (protocol 74, ADR-0244): an index in EditState::tracks, then
    // past them the aux buses in display order, then the Master.
    uint32_t track = 0;
    uint32_t slot = 0;   // 0..kInsertSlots-1, A..J
};

struct OpenPluginEditor {
    PluginEditorAddress at;
};

struct ClosePluginEditor {
    PluginEditorAddress at;
};

struct PluginEditorState {
    PluginEditorAddress at;
    uint64_t insert = 0;
    PluginEditorStatus state = PluginEditorStatus::Closed;
    std::string reason;
};

namespace detail {

inline CommandRequest editor_request(const char* command, const PluginEditorAddress& at) {
    CommandRequest r;
    r.command = command;
    r.target = static_cast<int32_t>(at.track);
    r.argument = std::to_string(at.slot);
    return r;
}

}  // namespace detail

inline CommandRequest to_request(const OpenPluginEditor& m) {
    return detail::editor_request(kCommandOpenPluginEditor, m.at);
}
inline CommandRequest to_request(const ClosePluginEditor& m) {
    return detail::editor_request(kCommandClosePluginEditor, m.at);
}

// Either command's target and argument, as a handler is given them. False,
// with `why`, for no track, a slot that is not 0..9, or anything after it.
inline bool parse_plugin_editor_address(int32_t target, const std::string& argument,
                                        PluginEditorAddress& out, std::string& why) {
    if (target < 0) {
        why = "name the track whose insert's editor to open or close";
        return false;
    }
    if (argument.find(' ') != std::string::npos) {
        why = "a plug-in editor opens as its own window; the argument is the slot alone, not \"" +
              argument + "\"";
        return false;
    }
    if (argument.size() != 1 || argument[0] < '0' ||
        static_cast<uint32_t>(argument[0] - '0') >= kInsertSlots) {
        why = "the slot is 0 to " + std::to_string(kInsertSlots - 1) + " (A to J), not \"" + argument + "\"";
        return false;
    }
    out.track = static_cast<uint32_t>(target);
    out.slot = static_cast<uint32_t>(argument[0] - '0');
    return true;
}

// Empty when `e`, a PluginEditor event, is one this version can show; else
// why not. The wire decoder refuses what this refuses, so a client never
// holds a half-understood editor state.
inline std::string plugin_editor_event_problem(const EngineEvent& e) {
    if (e.flags > kLastPluginEditorStatus)
        return "a plug-in editor event in state " + std::to_string(e.flags) + " this version does not define";
    if (e.track < 0) return "a plug-in editor event names no track";
    if (e.frame >= kInsertSlots) return "a plug-in editor event names slot " + std::to_string(e.frame);
    if (e.insert == 0) return "a plug-in editor event names no insert";
    const auto state = static_cast<PluginEditorStatus>(e.flags);
    if (!e.text.empty() && state != PluginEditorStatus::Failed && state != PluginEditorStatus::Closed)
        return "a plug-in editor that is opening or open carries no reason";
    return {};
}

inline EngineEvent to_event(const PluginEditorState& s) {
    EngineEvent e;
    e.kind = EventKind::PluginEditor;
    e.track = static_cast<int32_t>(s.at.track);
    e.frame = s.at.slot;
    e.insert = s.insert;
    e.flags = static_cast<uint32_t>(s.state);
    e.text = s.reason;
    return e;
}

// False, with `why`, for an event of another kind or one
// plugin_editor_event_problem() refuses.
inline bool from_event(const EngineEvent& e, PluginEditorState& out, std::string& why) {
    if (e.kind != EventKind::PluginEditor) {
        why = "not a plug-in editor event";
        return false;
    }
    why = plugin_editor_event_problem(e);
    if (!why.empty()) return false;
    out.at.track = static_cast<uint32_t>(e.track);
    out.at.slot = static_cast<uint32_t>(e.frame);
    out.insert = e.insert;
    out.state = static_cast<PluginEditorStatus>(e.flags);
    out.reason = e.text;
    return true;
}

}  // namespace sonora::api

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Choosing an amp capture or a cabinet response from the shared tone library
// in the insert's own panel (docs/user/tone-library.md). The amp's "model"
// slot takes a .nam and the cabinet's "ir" slot a .wav; the panel lists the
// library's items of that kind with a search box, and a click sends the
// library's file to the slot (plugin.file.set, ADR-0345). The engine copies
// it into the session's "Plugin Files/<sha256>/<sha256>.<ext>", so the session
// keeps the item's sha256 and a path relative to its own folder (ADR-0323 §2)
// and plays on a machine without the library.
//
// Qt-free: the view a panel draws. Control-thread code (it reads the
// library's folder).
#pragma once

#include <string>
#include <vector>

#include "sonora/ui_tone_match/shared_shelf.h"

namespace sonora::ui_tone_match {

// A file slot as the engine describes it (api::PluginFileSlotInfo).
struct PickerSlot {
    std::string id;
    std::string name;
    std::vector<std::string> extensions;
    std::string path;  // what it holds now; empty: nothing
};

struct PickerRow {
    std::string sha256;
    std::string name;
    std::string detail;
    std::string licence;
    bool present = true;   // false: listed, its file is missing, not choosable
    bool current = false;  // the slot holds this item
};

// What an empty slot holds: the capture or response compiled into the plug-in,
// which is what plays until a file is chosen. The panel shows it as
// "Loaded: Built-in", and its button of the same name goes back to it.
constexpr const char* kBuiltIn = "Built-in";

struct PickerView {
    bool visible = false;      // the plug-in is an amp or a cabinet with such a slot
    std::string slot_id;
    std::string title;         // "AMP CAPTURE" / "CABINET RESPONSE"
    std::string current;       // the item's library name, a file's own name, or kBuiltIn
    bool current_in_library = false;
    std::vector<PickerRow> rows;
    std::string empty_text;    // why the list is empty, and where to import
};

// Whether a plug-in with this LV2 URI or display name is Sonora's amp or
// cabinet, and which library kind and slot its picker fills. Tone Match and
// Tonal Trim have file slots too, filled by their own windows. The amp has a
// second picker, `response`: its cabinet's "ir" slot; nothing else does.
bool picker_target(const std::string& plugin_id, ampcab::LibraryKind& kind, std::string& slot_id,
                   bool response = false);

// The sha256 a slot path names: the "<sha256>/" folder of a session's
// Plugin Files, or the library's "<sha256>.<ext>". Empty when it names none.
std::string sha_of_slot_path(const std::string& path);

// `file_slots`: what plugin.file.get answered for the insert. (Not `slots`: a
// Qt translation unit that includes this header defines that word away.)
PickerView build_picker(const SharedShelf& shelf, const std::string& plugin_id,
                        const std::vector<PickerSlot>& file_slots, const std::string& query, bool response = false);

}  // namespace sonora::ui_tone_match

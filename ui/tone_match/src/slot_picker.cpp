// SPDX-License-Identifier: GPL-3.0-or-later
// The library picker of an amp or cabinet panel (slot_picker.h).
#include "sonora/ui_tone_match/slot_picker.h"

#include <algorithm>

namespace sonora::ui_tone_match {

namespace {

bool is_sha(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

std::string base_name(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// The native bundles' URIs (plugins/native/format: "urn:sonora:native:<name>"
// and "<name>-mono").
bool is_native(const std::string& plugin_id, const char* name) {
    const std::string uri = std::string("urn:sonora:native:") + name;
    return plugin_id == uri || plugin_id == uri + "-mono";
}

}  // namespace

bool picker_target(const std::string& plugin_id, ampcab::LibraryKind& kind, std::string& slot_id, bool response) {
    if (response) {
        if (!is_native(plugin_id, "amp")) return false;
        kind = ampcab::LibraryKind::Ir;
        slot_id = "ir";
        return true;
    }
    if (is_native(plugin_id, "amp")) {
        kind = ampcab::LibraryKind::Nam;
        slot_id = "model";
        return true;
    }
    if (is_native(plugin_id, "cab")) {
        kind = ampcab::LibraryKind::Ir;
        slot_id = "ir";
        return true;
    }
    return false;
}

std::string sha_of_slot_path(const std::string& path) {
    const std::string file = base_name(path);
    const std::string stem = file.substr(0, file.find('.'));
    if (is_sha(stem)) return stem;
    const std::size_t end = path.size() - file.size();
    if (end < 65) return {};
    const std::string dir = path.substr(end - 65, 64);
    return is_sha(dir) ? dir : std::string();
}

PickerView build_picker(const SharedShelf& shelf, const std::string& plugin_id,
                        const std::vector<PickerSlot>& slots, const std::string& query, bool response) {
    PickerView v;
    ampcab::LibraryKind kind = ampcab::LibraryKind::Nam;
    std::string slot_id;
    if (!picker_target(plugin_id, kind, slot_id, response)) return v;
    const auto slot = std::find_if(slots.begin(), slots.end(), [&](const PickerSlot& s) { return s.id == slot_id; });
    if (slot == slots.end()) return v;  // the engine did not offer the slot: no picker that cannot work
    const bool nam = kind == ampcab::LibraryKind::Nam;
    v.visible = true;
    v.slot_id = slot_id;
    // The amp's own response is heard only with its Response control at own.
    v.title = nam ? "AMP CAPTURE" : response ? "CABINET RESPONSE (RESPONSE: OWN)" : "CABINET RESPONSE";
    const std::string held = sha_of_slot_path(slot->path);
    // An empty slot is not silence: the amp plays its built-in capture and the
    // cabinet its built-in response (plugins/native amp.h, cab.h).
    v.current = slot->path.empty() ? kBuiltIn : base_name(slot->path);
    for (const ShelfRow& r : shelf.rows(kind, query, {})) {
        PickerRow row;
        row.sha256 = r.sha256;
        row.name = r.name;
        row.detail = r.detail;
        row.licence = r.licence;
        row.present = r.present;
        row.current = !held.empty() && r.sha256 == held;
        v.rows.push_back(std::move(row));
    }
    // The name is the library's even when the search hides the row.
    std::string path, name, why;
    if (!held.empty() && (shelf.file_of(held, path, name, why) || !name.empty())) {
        v.current = name;
        v.current_in_library = true;
    }
    if (v.rows.empty()) {
        if (!shelf.available())
            v.empty_text = "The tone library has no folder on this machine.";
        else if (!query.empty())
            v.empty_text = "Nothing in the library matches the search.";
        else
            v.empty_text = std::string("The library has no ") + (nam ? "amp captures" : "cabinet responses") +
                           " yet. Import them in Tone Match, Library tab.";
    }
    return v;
}

}  // namespace sonora::ui_tone_match

// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's plugin.file.set and plugin.file.get (ADR-0345, protocol 113):
// the scripted inserts' slots, refused as the engine refuses them, and the
// slot left as it was by any refusal.
#include "sonora/api/fake_engine.h"

#include <string>

#include "sonora/api/plugin_files.h"

namespace sonora::api::testing {

namespace {

bool parse_id(const std::string& s, uint64_t& out) {
    if (s.empty() || s.size() > 20) return false;
    out = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + static_cast<uint64_t>(c - '0');
    }
    return out != 0;
}

InsertInfo* find_insert(std::vector<InsertInfo>& inserts, uint64_t id) {
    for (InsertInfo& i : inserts)
        if (i.insert == id) return &i;
    return nullptr;
}

PluginFileSlotInfo* find_slot(InsertInfo& info, const std::string& id) {
    for (PluginFileSlotInfo& s : info.files)
        if (s.id == id) return &s;
    return nullptr;
}

}  // namespace

bool FakeEngine::files_command(const CommandRequest& r, std::string& text) {
    if (r.command == kCommandPluginFileGet) {
        uint64_t id = 0;
        if (!parse_id(r.argument, id)) {
            text = "plugin.file.get takes an insert id, not \"" + r.argument + "\"";
            return false;
        }
        const InsertInfo* info = find_insert(cfg_.insert_files, id);
        if (info == nullptr) {
            text = "no insert " + r.argument;
            return false;
        }
        text = encode_insert_info(*info);
        return true;
    }
    PluginFileSet set;
    if (!decode_plugin_file_set(r.argument, set, text)) return false;
    InsertInfo* info = find_insert(cfg_.insert_files, set.insert);
    if (info == nullptr) {
        text = "no insert " + std::to_string(set.insert);
        return false;
    }
    PluginFileSlotInfo* slot = find_slot(*info, set.slot);
    if (slot == nullptr) {
        text = "the plug-in has no file slot " + set.slot;
        return false;
    }
    if (!set.path.empty() && !file_fits_slot(*slot, set.path)) {
        text = slot->name + " does not take this kind of file";
        return false;
    }
    if (!set.path.empty() && !cfg_.file_load_refusal.empty()) {
        text = cfg_.file_load_refusal;
        return false;
    }
    slot->path = set.path;
    text = encode_insert_info(*info);
    return true;
}

}  // namespace sonora::api::testing

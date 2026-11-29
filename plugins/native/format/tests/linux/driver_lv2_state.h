// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the LV2 state scenarios share: the host's store of a saved state
// and the patch:Set a host sends for a file slot.
#pragma once

#include "driver_lv2.h"

namespace bundle_driver {

// --- --scenario state (LV2): a file slot carried in plugin state ----------

// What the host keeps of a saved state, and hands back on restore.
struct StateStore {
    struct Entry {
        std::string value;
        uint32_t type;
    };
    std::map<uint32_t, Entry> entries;
    static LV2_State_Status store(LV2_State_Handle h, uint32_t key, const void* value, size_t size,
                                  uint32_t type, uint32_t) {
        auto* s = static_cast<StateStore*>(h);
        s->entries[key] = {std::string(static_cast<const char*>(value), size), type};
        return LV2_STATE_SUCCESS;
    }
    static const void* retrieve(LV2_State_Handle h, uint32_t key, size_t* size, uint32_t* type, uint32_t* flags) {
        auto* s = static_cast<StateStore*>(h);
        const auto it = s->entries.find(key);
        if (it == s->entries.end()) return nullptr;
        *size = it->second.value.size();
        *type = it->second.type;
        *flags = LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE;
        return it->second.value.c_str();
    }
};

// The patch:Set a host sends to write a filename-path property, as the first
// event of the input sequence.
inline void forge_patch_set(Lv2Instance& in, LV2_URID property, const std::string& path) {
    LV2_Atom_Forge forge;
    lv2_atom_forge_init(&forge, &in.map);
    lv2_atom_forge_set_buffer(&forge, in.extra, sizeof in.extra);
    LV2_Atom_Forge_Frame seq_frame, obj_frame;
    lv2_atom_forge_sequence_head(&forge, &seq_frame, 0);
    lv2_atom_forge_frame_time(&forge, 0);
    lv2_atom_forge_object(&forge, &obj_frame, 0, UridMap::map(&in.urids, LV2_PATCH__Set));
    lv2_atom_forge_key(&forge, UridMap::map(&in.urids, LV2_PATCH__property));
    lv2_atom_forge_urid(&forge, property);
    lv2_atom_forge_key(&forge, UridMap::map(&in.urids, LV2_PATCH__value));
    lv2_atom_forge_path(&forge, path.c_str(), static_cast<uint32_t>(path.size() + 1));
    lv2_atom_forge_pop(&forge, &obj_frame);
    lv2_atom_forge_pop(&forge, &seq_frame);
}

inline void empty_events(Lv2Instance& in) {
    auto* seq = reinterpret_cast<LV2_Atom_Sequence*>(in.extra);
    seq->atom.size = sizeof(LV2_Atom_Sequence_Body);
    seq->atom.type = UridMap::map(&in.urids, LV2_ATOM__Sequence);
}

}  // namespace bundle_driver

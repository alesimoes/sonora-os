// SPDX-License-Identifier: GPL-3.0-or-later
#include "head_rig.h"

#include "cab_load.h"

namespace sonora::native::amp {

HeadSpec loaded_head(std::uint32_t voice, const HeadSwitches& s, const cabinets::Rig& r, const char** error,
                     const HeadEntry* table) {
    if (voice < kFirstHead || voice >= kFirstHead + kHeadCount) {
        *error = "no such head";
        return HeadSpec();
    }
    HeadSpec h = table[voice - kFirstHead].spec(s);
    if (h.empty()) {
        *error = "this head has no circuit yet";
        return HeadSpec();
    }
    if (!cab::speaker_load(r.cabinet, r.speaker, h.power.load.nominal_ohms, &h.power.load)) {
        *error = "this speaker has no impedance yet";
        return HeadSpec();
    }
    return h;
}

}  // namespace sonora::native::amp

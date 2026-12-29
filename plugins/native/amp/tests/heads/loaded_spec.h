// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head's printed circuit with its matched cabinet's speaker on it, for the tests that run its
// power stage: a head's own file leaves the load blank (ADR-0417 section 9).
#pragma once

#include <cstdint>

#include "../../src/heads/head_rig.h"

namespace sonora::native::suites::amp_heads {

// `head`: its row in amp::kCircuits. cells is 0, and *error says why, when refused.
inline amp::HeadSpec matched_head(std::uint32_t head, const amp::HeadSwitches& s, const char** error) {
    const std::uint32_t voice = amp::kFirstHead + head;
    return amp::loaded_head(voice, s, cabinets::rig(voice, {}), error, amp::kCircuits);
}

}  // namespace sonora::native::suites::amp_heads

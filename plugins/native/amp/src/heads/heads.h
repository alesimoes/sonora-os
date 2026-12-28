// SPDX-License-Identifier: GPL-3.0-or-later
//
// The heads there are (ADR-0417), by the "voice" choice that plays them.
// Not real-time: called from prepare().
#pragma once

#include "../voice_spec.h"
#include "head_spec.h"

namespace sonora::native::amp {

constexpr std::uint32_t kFirstHead = kVoiceCount + 1;  // "razor"

HeadSpec razor(const HeadSwitches& s);
HeadSpec brass(const HeadSwitches& s);
HeadSpec crown_head(const HeadSwitches& s);
HeadSpec anvil(const HeadSwitches& s);
HeadSpec chime(const HeadSwitches& s);
HeadSpec bulwark(const HeadSwitches& s);
HeadSpec forge(const HeadSwitches& s);
HeadSpec ember(const HeadSwitches& s);
HeadSpec apex(const HeadSwitches& s);

struct HeadEntry {
    const char* name;  // the "voice" choice's text
    HeadSpec (*spec)(const HeadSwitches&);
};
// In the order of amp::Voice, from Razor on. Append only.
inline constexpr HeadEntry kHeads[] = {
    {"razor", razor}, {"brass", brass}, {"crown head", crown_head}, {"anvil", anvil}, {"chime", chime},
    {"bulwark", bulwark}, {"forge", forge}, {"ember", ember}, {"apex", apex},
};
constexpr std::uint32_t kHeadCount = sizeof kHeads / sizeof kHeads[0];

}  // namespace sonora::native::amp

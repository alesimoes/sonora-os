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

// The same heads as cascades (voicing_<head>.cpp): what AS Amp plays. The functions
// above are the printed circuits, solved part by part by the circuit tests.
HeadSpec razor_voice(const HeadSwitches& s);
HeadSpec brass_voice(const HeadSwitches& s);
HeadSpec crown_head_voice(const HeadSwitches& s);
HeadSpec anvil_voice(const HeadSwitches& s);
HeadSpec chime_voice(const HeadSwitches& s);
HeadSpec forge_voice(const HeadSwitches& s);
HeadSpec ember_voice(const HeadSwitches& s);
HeadSpec apex_voice(const HeadSwitches& s);

struct HeadEntry {
    const char* name;  // the "voice" choice's text
    HeadSpec (*spec)(const HeadSwitches&);
};
// In the order of amp::Voice, from Razor on. Append only.
inline constexpr HeadEntry kHeads[] = {
    {"razor", razor_voice}, {"brass", brass_voice}, {"crown head", crown_head_voice}, {"anvil", anvil_voice},
    {"chime", chime_voice}, {"bulwark", bulwark},   {"forge", forge_voice},           {"ember", ember_voice},
    {"apex", apex_voice},
};
// Bulwark has no printed circuit here.
inline constexpr HeadEntry kCircuits[] = {
    {"razor", razor}, {"brass", brass}, {"crown head", crown_head}, {"anvil", anvil}, {"chime", chime},
    {"bulwark", bulwark}, {"forge", forge}, {"ember", ember}, {"apex", apex},
};
constexpr std::uint32_t kHeadCount = sizeof kHeads / sizeof kHeads[0];

}  // namespace sonora::native::amp

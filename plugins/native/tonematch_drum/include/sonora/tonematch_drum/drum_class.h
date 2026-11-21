// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two drum classes Tone Match Drum serves (ADR-0325 §1). The plugin is
// a neutral module and cannot see sonora-analyze's InstrumentClass; the
// names are the same strings ("kick", "snare"), so the wire is one.
#pragma once

#include <string_view>

namespace sonora::tonematch_drum {

enum class DrumClass { Kick, Snare };

inline const char* drum_class_name(DrumClass c) noexcept { return c == DrumClass::Snare ? "snare" : "kick"; }

inline bool parse_drum_class(std::string_view s, DrumClass& out) noexcept {
    if (s == "kick") out = DrumClass::Kick;
    else if (s == "snare") out = DrumClass::Snare;
    else return false;
    return true;
}

}  // namespace sonora::tonematch_drum

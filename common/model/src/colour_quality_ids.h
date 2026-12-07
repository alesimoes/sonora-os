// SPDX-License-Identifier: GPL-3.0-or-later
//
// The colour processors whose default Quality moved from off to 4x (ADR-0011
// Amendment 5), as a session names them, for the v33 -> v34 migration. The
// model loads no plugin, so these are constants; the tests
// native_colour_quality_table_* (plugins/host/tests/colour_quality_table.cmake)
// probe the built bundles and fail when one of them disagrees.
//
// An LV2 value is plain and keyed by the port symbol. A VST3 value is
// normalised and keyed by the ParamID, the parameter table index plus one
// (as tuner_vst3.h): off is the last of four choices, so 3 / 3.
#pragma once

#include <cstdint>

namespace sonora::model::colour_quality {

struct Processor {
    const char* lv2;
    const char* lv2_mono;
    const char* vst3;       // class id, 32 upper-case hex digits
    const char* vst3_mono;
    std::uint32_t vst3_param;
};

inline constexpr Processor kProcessors[] = {
    {"urn:sonora:native:tube", "urn:sonora:native:tube-mono",
     "2046504473616C6362744E5361726E53", "2046504473616C6362744D5361726E53", 6},
    {"urn:sonora:native:saturator", "urn:sonora:native:saturator-mono",
     "2046504473616C6361734E5361726E53", "2046504473616C6361734D5361726E53", 9},
    {"urn:sonora:native:tape", "urn:sonora:native:tape-mono",
     "2046504473616C6370744E5361726E53", "2046504473616C6370744D5361726E53", 10},
    {"urn:sonora:native:mixbus", "urn:sonora:native:mixbus-mono",
     "2046504473616C63626D4E5361726E53", "2046504473616C63626D4D5361726E53", 13},
};

inline constexpr const char* kLv2Key = "quality";
inline constexpr float kLv2Off = 3.0f;
inline constexpr float kVst3Off = 1.0f;

}  // namespace sonora::model::colour_quality

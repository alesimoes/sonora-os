// SPDX-License-Identifier: GPL-3.0-or-later
//
// Versions as the update check compares them (ADR-0344 section 2): the
// "MAJOR.MINOR.PATCH" core, an optional "-pre" that sorts below the release,
// and build metadata after '+' that is ignored. The running version's
// Debian form "1.2.3+4.gabc" (ADR-0343) is therefore 1.2.3: a manifest
// offering 1.2.3 again is not newer, so nothing downgrades it.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::update {

struct Version {
    uint32_t major = 0;
    uint32_t minor = 0;
    uint32_t patch = 0;
    std::string pre;   // empty for a release
};

// False for anything but digits.digits.digits[-pre][+build].
bool parse_version(std::string_view text, Version& out);
// <0, 0, >0. A pre-release sorts below its release; two pre-releases by
// their text.
int compare_versions(const Version& a, const Version& b);

}  // namespace sonora::update

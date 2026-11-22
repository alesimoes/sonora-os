// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reading a manifest whose signature has already passed (ADR-0344
// section 2). Strict: every field the rules use must be there and well
// formed, URLs https, digests 64 lower-case hex; an artifact of an unknown
// kind is skipped so a later manifest may list more.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "sonora/update/manifest.h"

namespace sonora::update {

// "https://host..." with a host; anything else, http included, is not.
bool is_https_url(std::string_view url);

// "AAAA-MM-DD" to days since 1970-01-01; false when not a real date.
bool parse_date(std::string_view text, int64_t& days);

// False with `why` (words for the About window) on any departure. Only
// ever called on bytes whose signature passed: see UpdateChecker.
bool parse_manifest(std::string_view bytes, Manifest& out, std::string& why);

}  // namespace sonora::update

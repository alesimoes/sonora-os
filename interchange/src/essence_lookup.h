// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>

namespace sonora::interchange {

enum class EssenceFind { Found, Missing, Ambiguous };

// Looks for the media file a mapper source path names, for the importers that
// copy it into the session. Exact path and same-folder candidates win (the importer's folder, its
// Audio Files and Media, and ../res and ../Audio Files as Pro Tools exports
// lay them out); only
// then is the importer's own folder tree searched by name (two levels). More
// than one match is Ambiguous, with every candidate listed in `detail`:
// guessing would copy another session's audio.
EssenceFind find_essence(const std::filesystem::path& dir, const std::string& rel,
                         std::filesystem::path& found, std::string& detail);

}  // namespace sonora::interchange

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The key a kept session file is known by in SessionFolder. A save names
// its file the way the caller spelled it (the interface passes Qt's "C:/a/b"),
// while the folder scan builds "C:/a\b" from the folder and the entry: on
// Windows the two spellings of one file must be one key, or the scan drops
// the file the save just recorded, and with it the sequences only it names.
#pragma once

#include <filesystem>
#include <string>

namespace sonora::session_files {

// Lexically normal, in the platform's preferred separators; no disk access.
inline std::string kept_file_key(const std::filesystem::path& file) {
    return file.lexically_normal().make_preferred().string();
}

}  // namespace sonora::session_files

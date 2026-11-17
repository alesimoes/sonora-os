// SPDX-License-Identifier: GPL-3.0-or-later
//
// One kept session file, one key: the spelling a save is given and the one
// the folder scan builds must agree, or the scan drops the file the save
// recorded and cleanup deletes the sequences only it names (the MSVC
// job's ui_edit, test_midi_sequence_files: the current file's new
// sequence was deleted after the second save).
#include <cstdio>
#include <filesystem>

#include "kept_file_key.h"

namespace fs = std::filesystem;
using sonora::session_files::kept_file_key;

namespace {

int failures = 0;

void same(const fs::path& said, const fs::path& scanned) {
    if (kept_file_key(said) == kept_file_key(scanned)) return;
    std::fprintf(stderr, "FAIL: %s keys as %s, %s as %s\n", said.string().c_str(), kept_file_key(said).c_str(),
                 scanned.string().c_str(), kept_file_key(scanned).c_str());
    ++failures;
}

}  // namespace

int main() {
    // What the scan builds: the folder joined with the entry's name.
#ifdef _WIN32
    same("C:/s/Mix/Mix.sonora", fs::path("C:/s/Mix") / "Mix.sonora");
    same("C:/s/Mix/Session File Backups/Mix.v3.sonora",
         fs::path("C:/s/Mix") / "Session File Backups" / "Mix.v3.sonora");
    same("C:\\s\\Mix\\Mix.sonora", fs::path("C:/s/Mix") / "Mix.sonora");
#endif
    same("/s/Mix/Mix.sonora", fs::path("/s/Mix") / "Mix.sonora");
    same("/s/Mix/./Mix.sonora", fs::path("/s/Mix") / "Mix.sonora");
    same("/s/Mix//Session File Backups/Mix.v3.sonora",
         fs::path("/s/Mix") / "Session File Backups" / "Mix.v3.sonora");
    // Two files stay two keys.
    if (kept_file_key("/s/Mix/Mix.sonora") == kept_file_key("/s/Mix/Session File Backups/Mix.sonora")) {
        std::fprintf(stderr, "FAIL: a backup keys as its session file\n");
        ++failures;
    }
    if (failures != 0) return 1;
    std::printf("kept_file_key: passed\n");
    return 0;
}

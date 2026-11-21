// SPDX-License-Identifier: GPL-3.0-or-later
//
// DiskPresetFiles on a real temporary folder (never the user's config):
// atomic replace, no temp left behind, size cap, listing.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

#include "sonora/presets/disk_preset_files.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

namespace fs = std::filesystem;
using namespace sonora::presets;

int main() {
    std::random_device rd;
    const fs::path root =
        fs::temp_directory_path() / ("sonora-presets-test-" + std::to_string(rd()));
    const std::string dir = (root / "user" / "guitar").string();
    DiskPresetFiles files;
    std::string err;
    std::vector<std::string> names;

    CHECK(files.list(dir, names, err) && names.empty());  // missing folder = empty
    CHECK(files.write_atomic(dir, "a-00000000.preset.json", "first", err));
    CHECK(files.write_atomic(dir, "a-00000000.preset.json", "second, longer", err));
    std::string out;
    CHECK(files.read(dir + "/a-00000000.preset.json", 1024, out, err) && out == "second, longer");
    CHECK(!files.read(dir + "/a-00000000.preset.json", 4, out, err));

    // A temp file left by a killed writer does not block the next write.
    { std::ofstream(dir + "/.b-00000000.preset.json.tmp") << "stale"; }
    CHECK(files.write_atomic(dir, "b-00000000.preset.json", "ok", err));
    fs::create_directory(dir + "/subfolder");
    names.clear();
    CHECK(files.list(dir, names, err));
    std::sort(names.begin(), names.end());
    CHECK(names.size() == 2);  // no temp, no folder
    CHECK(names[0] == "a-00000000.preset.json" && names[1] == "b-00000000.preset.json");

    CHECK(files.remove(dir + "/b-00000000.preset.json", err));
    CHECK(!files.remove(dir + "/b-00000000.preset.json", err));
    CHECK(!files.read(dir + "/missing", 1024, out, err));

    const PresetDirs d = system_preset_dirs("/opt/sonora-test/share/sonora");
    CHECK(d.factory == "/opt/sonora-test/share/sonora/presets");
    CHECK(d.user.empty() || d.user.size() > 8);

    std::error_code ec;
    fs::remove_all(root, ec);
    std::printf("presets_disk: ok\n");
    return 0;
}

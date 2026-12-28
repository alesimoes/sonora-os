// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kits a user picks by name (ADR-0400 section 5): saved, listed,
// replaced only when asked, deleted only from the user's own folder, and a
// damaged file listed with its reason without hiding the others.
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/drumkit/fakes.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/drumkit/kit_library.h"

using namespace sonora::drumkit;

int main() {
    const std::string root = test_folder("sonora_drumkit_library");
    KitFolders folders;
    folders.user = root + "/user";
    CHECK(list_kits(folders).empty());  // the folder is not there yet

    std::string path, error;
    bool taken = false;
    DrumKit b = fake_kit();
    b.name = "B ../../kit";
    CHECK(save_kit(folders, b, false, path, taken, error));
    CHECK(std::filesystem::path(path).parent_path() == std::filesystem::path(folders.user));
    DrumKit a = fake_layered_kit();
    a.name = "A kit";
    std::string a_path;
    CHECK(save_kit(folders, a, false, a_path, taken, error));

    CHECK(!save_kit(folders, a, false, path, taken, error) && taken && !error.empty());
    CHECK(save_kit(folders, a, true, path, taken, error) && !taken && path == a_path);

    std::ofstream(folders.user + "/damaged.askit") << "not a kit";
    std::ofstream(folders.user + "/notes.txt") << "not listed";
    std::vector<KitEntry> kits = list_kits(folders);
    CHECK(kits.size() == 3);
    CHECK(kits[0].info.name == "A kit" && kits[0].problem.empty() && kits[0].info.snare.samples == 3);
    CHECK(kits[0].bytes > 0 && kits[0].origin == KitOrigin::User);
    CHECK(kits[1].info.name == b.name);
    CHECK(kits[2].info.name == "damaged" && !kits[2].problem.empty());

    // The place kept for factory kits: first, and never deleted from here.
    folders.factory = root + "/factory";
    CHECK(write_kit(folders.factory + "/z.askit", fake_kit(), error));
    kits = list_kits(folders);
    CHECK(kits.size() == 4 && kits[0].origin == KitOrigin::Factory);
    CHECK(!remove_kit(folders, kits[0].path, error));
    CHECK(!remove_kit(folders, folders.user + "/../factory/z.askit", error));
    CHECK(!remove_kit(folders, folders.user + "/notes.txt", error));
    CHECK(remove_kit(folders, a_path, error));
    CHECK(!remove_kit(folders, a_path, error));
    CHECK(list_kits(folders).size() == 3);

    CHECK(!save_kit(KitFolders(), a, false, path, taken, error) && !taken && !error.empty());
    std::filesystem::remove_all(root);
    std::printf("dsp_drumkit_library: ok\n");
    return 0;
}

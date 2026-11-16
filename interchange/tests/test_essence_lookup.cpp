// SPDX-License-Identifier: GPL-3.0-or-later
// Essence lookup: a single match in the importer's own tree resolves, two
// same-named files in different folders are an error naming both, and a file in
// a sibling session's folder is never picked up.
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "essence_lookup.h"

using namespace sonora::interchange;
namespace fs = std::filesystem;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

static void touch(const fs::path& p) {
    fs::create_directories(p.parent_path());
    std::ofstream(p.string()) << "x";
}

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora_essence_lookup";
    fs::remove_all(root);
    const fs::path a = root / "sessionA", b = root / "sessionB";
    touch(a / "x.aaf");
    touch(b / "Audio 1_01.wav");  // another session's media, same name
    fs::path found;
    std::string detail;

    CHECK(find_essence(a, "Audio Files/Audio 1_01.wav", found, detail) == EssenceFind::Missing);

    touch(a / "res" / "Audio 1_01.wav");
    CHECK(find_essence(a, "Audio Files/Audio 1_01.wav", found, detail) == EssenceFind::Found);
    CHECK(found == a / "res" / "Audio 1_01.wav");

    touch(a / "other" / "Audio 1_01.wav");
    detail.clear();
    CHECK(find_essence(a, "Audio Files/Audio 1_01.wav", found, detail) == EssenceFind::Ambiguous);
    CHECK(detail.find("res") != std::string::npos && detail.find("other") != std::string::npos);

    touch(a / "Audio Files" / "Audio 1_01.wav");  // a same-folder candidate wins over the search
    CHECK(find_essence(a, "Audio Files/Audio 1_01.wav", found, detail) == EssenceFind::Found);
    CHECK(found == a / "Audio Files" / "Audio 1_01.wav");

    // Pro Tools exports the AAF in one folder and the WAVs in ../res.
    const fs::path c = root / "export" / "aaf";
    touch(c / "mix.aaf");
    touch(root / "export" / "res" / "Kick.wav");
    CHECK(find_essence(c, "Audio Files/Kick.wav", found, detail) == EssenceFind::Found);
    CHECK(fs::equivalent(found, root / "export" / "res" / "Kick.wav"));
    touch(root / "export" / "Audio Files" / "Snare.wav");
    CHECK(find_essence(c, "Audio Files/Snare.wav", found, detail) == EssenceFind::Found);

    fs::remove_all(root);
    return fails ? 1 : 0;
}

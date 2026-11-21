// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0330 contract, library: two tiers over the in-memory file fake,
// precedence, deterministic order, invalid files listed with their reason,
// ids that cannot leave their folder.
#include "presets_fixture.h"
#include "sonora/presets/preset_library.h"

using namespace sonora::presets;
using presets_test::bytes_of;
using presets_test::sample;

namespace {

const FakePluginCatalog kCatalog = presets_test::catalog();
const PresetDirs kDirs{"/share/sonora/presets", "/cfg/sonora/presets"};

Preset factory_preset(const std::string& name) {
    Preset p = sample();
    p.name = name;
    p.provenance.source = Source::Factory;
    p.neural.reset();
    return p;
}

void ship(FakePresetFiles& fs, const Preset& p) {
    fs.files[kDirs.factory + "/" + to_string(p.family) + "/" + preset_file_name(p.family, p.name)] =
        bytes_of(p);
}

void file_names() {
    const std::string f = preset_file_name(Family::Guitar, "Synthetic Tight Edge");
    CHECK(f.compare(0, 21, "synthetic-tight-edge-") == 0);
    CHECK(f.size() == 21 + 8 + 12);
    CHECK(f == preset_file_name(Family::Guitar, "Synthetic Tight Edge"));
    CHECK(f != preset_file_name(Family::Drums, "Synthetic Tight Edge"));
    // Hostile names never reach the path: only [a-z0-9-] survive.
    const std::string h = preset_file_name(Family::Guitar, "../../x/..\\evil");
    CHECK(h.find('/') == std::string::npos && h.find('\\') == std::string::npos);
    CHECK(h.find("..") == std::string::npos && h.compare(0, 7, "x-evil-") == 0);
    CHECK(preset_file_name(Family::Mix, "\xC3\xA9\xC3\xA9").compare(0, 7, "preset-") == 0);
}

void put_get_list_remove() {
    FakePresetFiles fs;
    PresetLibrary lib(kDirs, fs, kCatalog);
    std::string id, err;
    CHECK(lib.put(sample(), id, err));
    CHECK(id == "user/guitar/" + preset_file_name(Family::Guitar, sample().name));
    CHECK(fs.files.count(kDirs.user + "/guitar/" + preset_file_name(Family::Guitar, sample().name)));
    Preset got;
    CHECK(lib.get(id, got, err));
    CHECK(bytes_of(got) == bytes_of(sample()));
    std::vector<PresetEntry> list;
    CHECK(lib.list(Family::Guitar, list, err));
    CHECK(list.size() == 1 && list[0].valid && list[0].tier == Tier::User);
    CHECK(lib.list(Family::Drums, list, err) && list.empty());
    CHECK(lib.remove(id, err));
    CHECK(!lib.get(id, got, err));
    CHECK(!lib.remove(id, err));
}

void put_refuses() {
    FakePresetFiles fs;
    PresetLibrary lib(kDirs, fs, kCatalog);
    std::string id, err;
    Preset bad = sample();
    bad.chain[1].params["gain"] = 99.0f;
    CHECK(!lib.put(bad, id, err) && err.find("params.gain") != std::string::npos);
    CHECK(!lib.put(factory_preset("Claims Factory"), id, err));
    CHECK(fs.writes == 0);
    fs.fail_writes = true;
    CHECK(!lib.put(sample(), id, err) && !err.empty());
    PresetLibrary no_user(PresetDirs{kDirs.factory, ""}, fs, kCatalog);
    CHECK(!no_user.put(sample(), id, err));
}

void precedence_and_order() {
    FakePresetFiles fs;
    ship(fs, factory_preset("Zeta Clean"));
    ship(fs, factory_preset("Alpha Crunch"));
    ship(fs, factory_preset("Mid Edge"));
    PresetLibrary lib(kDirs, fs, kCatalog);
    std::string id, err;
    Preset mine = sample();
    mine.name = "Mid Edge";  // same name as a factory preset: shadows it
    CHECK(lib.put(mine, id, err));
    mine.name = "Beta Mine";
    CHECK(lib.put(mine, id, err));
    std::vector<PresetEntry> list;
    CHECK(lib.list(Family::Guitar, list, err));
    CHECK(list.size() == 4);
    CHECK(list[0].name == "Alpha Crunch" && list[0].tier == Tier::Factory);
    CHECK(list[1].name == "Zeta Clean" && list[1].tier == Tier::Factory);
    CHECK(list[2].name == "Beta Mine" && list[2].tier == Tier::User);
    CHECK(list[3].name == "Mid Edge" && list[3].tier == Tier::User);
    // The factory file is untouched and still readable by its own id.
    Preset f;
    CHECK(lib.get("factory/guitar/" + preset_file_name(Family::Guitar, "Mid Edge"), f, err));
    CHECK(f.provenance.source == Source::Factory);
    CHECK(!lib.remove("factory/guitar/" + preset_file_name(Family::Guitar, "Zeta Clean"), err));
    // Same order whatever order the files were listed in.
    std::vector<PresetEntry> again;
    CHECK(lib.list(Family::Guitar, again, err));
    for (std::size_t i = 0; i < list.size(); ++i) CHECK(again[i].id == list[i].id);
}

void invalid_files_listed_not_loaded() {
    FakePresetFiles fs;
    const std::string dir = kDirs.user + "/guitar/";
    const std::string good = bytes_of(sample());
    fs.files[dir + "truncated-0000aaaa.preset.json"] = good.substr(0, good.size() / 2);
    std::string tampered = good;
    tampered.replace(tampered.find("6.5"), 3, "9.5");
    fs.files[dir + "tampered-0000bbbb.preset.json"] = tampered;
    Preset drums = sample();  // valid, but filed in the wrong family folder
    drums.family = Family::Drums;
    drums.neural.reset();
    drums.style.gain_class.reset();
    fs.files[dir + "wrong-family-0000cccc.preset.json"] = bytes_of(drums);
    Preset nonfactory = factory_preset("Not Really");
    nonfactory.provenance.source = Source::User;
    fs.files[kDirs.factory + "/guitar/" + preset_file_name(Family::Guitar, "Not Really")] =
        bytes_of(nonfactory);
    fs.files[dir + ".interrupted.preset.json.tmp"] = "partial";
    fs.files[dir + "notes.txt"] = "foreign";
    PresetLibrary lib(kDirs, fs, kCatalog);
    std::vector<PresetEntry> list;
    std::string err;
    CHECK(lib.list(Family::Guitar, list, err));
    CHECK(list.size() == 4);
    for (const auto& e : list) {
        CHECK(!e.valid && !e.reason.empty() && e.name.empty());
    }
    Preset out;
    CHECK(!lib.get("user/guitar/tampered-0000bbbb.preset.json", out, err));
    CHECK(err.find("sha256") != std::string::npos);
}

void hostile_ids() {
    FakePresetFiles fs;
    fs.files["/cfg/sonora/secret.preset.json"] = bytes_of(sample());
    PresetLibrary lib(kDirs, fs, kCatalog);
    Preset out;
    std::string err;
    for (const char* id :
         {"user/guitar/../secret.preset.json", "user/guitar/../../sonora/x-00000000.preset.json",
          "user/../guitar/a-00000000.preset.json", "system/guitar/a-00000000.preset.json",
          "user/kazoo/a-00000000.preset.json", "user/guitar/A-00000000.preset.json",
          "user/guitar/a-0000000g.preset.json", "user/guitar/a-00000000.json",
          "user/guitar/-00000000.preset.json", "user/guitar/sub/a-00000000.preset.json", "",
          "user", "user/guitar/"}) {
        err.clear();
        CHECK(!lib.get(id, out, err));
        CHECK(err == "not a preset id");
        CHECK(!lib.remove(id, err));
    }
    CHECK(fs.files.size() == 1);
}

}  // namespace

int main() {
    file_names();
    put_get_list_remove();
    put_refuses();
    precedence_and_order();
    invalid_files_listed_not_loaded();
    hostile_ids();
    std::printf("presets_library: ok\n");
    return 0;
}

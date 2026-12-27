// SPDX-License-Identifier: GPL-3.0-or-later
//
// One plug-in's presets (ADR-0393): the file's codec and what it refuses, and
// the two tiers over files in memory: factory order, the user's saved,
// replaced only when asked, deleted, a damaged file reported without hiding
// the others, and no typed text ever in a path.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "sonora/presets/fake_presets.h"
#include "sonora/presets/param_preset.h"
#include "sonora/presets/param_preset_library.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

using namespace sonora::presets;

namespace {

const char* const kEq = R"({
  "format": "sonora.plugin-preset/1",
  "plugin": "eq",
  "keep": ["key"],
  "presets": [
    {"name": "Vocal Clear", "group": "Vocals", "params": {"hpf_on": 1, "hpf_freq": 90}},
    {"name": "Kick Weight", "group": "Kick", "params": {"bell1_gain": -4.5}}
  ]
})";

std::string with(const std::string& from, const std::string& to) {
    std::string s = kEq;
    const std::size_t at = s.find(from);
    CHECK(at != std::string::npos);
    return s.replace(at, from.size(), to);
}

void refuses(const std::string& bytes, const char* says) {
    ParamPresetFile out;
    out.plugin = "untouched";
    std::string error;
    CHECK(!parse_param_presets(bytes, out, error));
    if (error.find(says) == std::string::npos)
        std::printf("expected \"%s\" in \"%s\"\n", says, error.c_str());
    CHECK(error.find(says) != std::string::npos);
    CHECK(out.plugin == "untouched");
}

void codec() {
    ParamPresetFile f;
    std::string error, bytes;
    CHECK(parse_param_presets(kEq, f, error));
    CHECK(f.plugin == "eq" && f.presets.size() == 2 && f.keep.count("key") == 1);
    CHECK(f.presets[0].name == "Vocal Clear" && f.presets[0].group == "Vocals");
    CHECK(f.presets[0].params.at("hpf_freq") == 90.0f && f.presets[1].params.at("bell1_gain") == -4.5f);
    CHECK(write_param_presets(f, bytes, error));
    ParamPresetFile again;
    std::string twice;
    CHECK(parse_param_presets(bytes, again, error) && write_param_presets(again, twice, error));
    CHECK(bytes == twice && again.presets[1].params == f.presets[1].params && again.keep == f.keep);

    refuses("{", "line 1");
    refuses("[]", "not a plug-in preset file");
    refuses(with("preset/1", "preset/2"), "another version");
    refuses(with("\"eq\"", "\"../eq\""), "does not name");
    refuses(with("\"group\": \"Kick\"", "\"group\": \"Kick\", \"x\": 1"), "unknown key");
    refuses(with("\"group\": \"Kick\", ", ""), "no \"group\"");
    refuses(with("Kick Weight", "Vocal Clear"), "two presets");
    refuses(with("Kick Weight", " Kick"), "space");
    refuses(with("-4.5", "\"loud\""), "not a number");
    refuses(with("-4.5", "1e99"), "not a number");
    CHECK(!preset_name_problem(std::string(65, 'a')).empty());
    CHECK(!preset_name_problem("a\nb").empty() && preset_name_problem("Voz \xC3\xA0 frente").empty());
    CHECK(never_in_a_preset("bypass") && never_in_a_preset("quality") && !never_in_a_preset("drive"));
}

ParamPreset mine(const char* name, float gain) {
    ParamPreset p;
    p.name = name;
    p.group = "My presets";
    p.params["bell1_gain"] = gain;
    return p;
}

void library() {
    FakePresetFiles files;
    const auto factory = [](const std::string& native, std::string& bytes) {
        if (native != "eq") return false;
        bytes = kEq;
        return true;
    };
    ParamPresetLibrary lib(factory, "/user", files);
    CHECK(lib.list("eq").entries.size() == 2 && lib.list("eq").problems.empty());
    CHECK(lib.list("tape").entries.empty() && lib.list("tape").problems.empty());
    CHECK(lib.list("../eq").entries.empty());

    std::string id, error;
    bool taken = false;
    CHECK(lib.save("eq", mine("../../Zed", 1.0f), false, id, taken, error));
    for (const auto& f : files.files) CHECK(f.first.find("..") == std::string::npos);
    std::string first;
    CHECK(lib.save("eq", mine("Alpha", 2.0f), false, first, taken, error));
    ParamPresetList l = lib.list("eq");
    CHECK(l.entries.size() == 4 && l.keep.count("key") == 1);
    CHECK(!l.entries[0].user && l.entries[0].preset.name == "Vocal Clear");
    CHECK(l.entries[2].user && l.entries[2].preset.name == "../../Zed" && l.entries[3].preset.name == "Alpha");
    CHECK(lib.list("tape").entries.empty());  // a plug-in's presets are its own

    // The same name: only when asked, and in the same file.
    CHECK(!lib.save("eq", mine("Alpha", 5.0f), false, id, taken, error) && taken);
    CHECK(lib.save("eq", mine("Alpha", 5.0f), true, id, taken, error) && !taken && id == first);
    CHECK(lib.list("eq").entries.size() == 4);
    CHECK(lib.list("eq").entries[3].preset.params.at("bell1_gain") == 5.0f);
    CHECK(!lib.save("eq", mine("Vocal Clear", 0.0f), true, id, taken, error) && !taken);
    CHECK(error.find("factory") != std::string::npos);
    CHECK(!lib.save("eq", mine("", 0.0f), false, id, taken, error));

    // A damaged file is said, and the rest still lists.
    files.files["/user/eq/0123456789abcdef.json"] = "{ damaged";
    files.files["/user/eq/notes.txt"] = "not ours";
    l = lib.list("eq");
    CHECK(l.entries.size() == 4 && l.problems.size() == 1);

    CHECK(!lib.remove("eq", "factory:Vocal Clear", error));
    CHECK(!lib.remove("eq", "user:../../etc/passwd", error));
    CHECK(lib.remove("eq", first, error) && lib.list("eq").entries.size() == 3);
    CHECK(!lib.remove("eq", first, error));

    files.fail_writes = true;
    CHECK(!lib.save("eq", mine("Beta", 1.0f), false, id, taken, error) && !error.empty() && !taken);

    // No folder for this user: factory presets still work.
    ParamPresetLibrary homeless(factory, "", files);
    CHECK(homeless.list("eq").entries.size() == 2);
    CHECK(!homeless.save("eq", mine("Beta", 1.0f), false, id, taken, error));
}

}  // namespace

int main() {
    codec();
    library();
    std::printf("param presets: ok\n");
    return 0;
}

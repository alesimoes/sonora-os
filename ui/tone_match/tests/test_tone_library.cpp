// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Library tab's data (spec section 5): the three lists over real folders,
// rename that touches only the card's name, delete that refuses a tone a
// plugin uses, and the copies between a session and the preset folder (never
// rewritten, never a model whose bytes do not match its name).
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "sonora/json/json.h"
#include "sonora/sha256.h"
#include "sonora/tonematch/fakes.h"
#include "sonora/ui_tone_match/tone_library.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
namespace tmc = sonora::tonematch;
namespace json = sonora::json;
namespace fs = std::filesystem;

namespace {

struct Folders {
    fs::path root, session, base, presets;
    Folders() {
        static int n = 0;
        std::error_code ec;
        root = fs::temp_directory_path(ec) / ("sonora-tml-" + std::to_string(::getpid()) + "-" + std::to_string(n++));
        session = root / "session";
        base = root / "base";
        presets = root / "presets";
        for (const auto& p : {session / "assets" / "tonematch", base, presets}) fs::create_directories(p, ec);
    }
    ~Folders() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    fs::path assets() const { return session / "assets" / "tonematch"; }
    ToneLibrary lib() const { return ToneLibrary({session.string(), base.string(), presets.string()}); }
};

void put(const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; }

std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::string card_text(const tmc::TonematchBlock& b, const std::string& name, const std::string& date) {
    json::Value root = json::Value::object();
    if (!name.empty()) root.set("name", json::Value::string(name));
    root.set("kind", json::Value::string("tone"));
    if (!date.empty()) root.set("date", json::Value::string(date));
    root.set("tonematch", tmc::tonematch_value(b));
    std::string out, error;
    json::write(root, out, error);
    return out;
}

// A tone in `dir`: its model bytes name it. Returns the sha256.
std::string make_tone(const fs::path& dir, const std::string& model, tmc::TonematchBlock b, const std::string& name,
                      const std::string& date, const std::string& eco_model = {}) {
    const std::string sha = sonora::sha256_hex(model);
    if (!eco_model.empty()) {
        b.eco_variant_sha256 = sonora::sha256_hex(eco_model);
        put(dir / (b.eco_variant_sha256 + ".nam"), eco_model);
    }
    put(dir / (sha + ".nam"), model);
    put(dir / (sha + ".card.json"), card_text(b, name, date));
    return sha;
}

int test_the_session_list_shows_name_mode_tier_date_and_licence() {
    Folders f;
    tmc::TonematchBlock cap = tmc::fakes::fake_block(tmc::Mode::Capture);
    tmc::TonematchBlock mix = tmc::fakes::fake_block(tmc::Mode::Mix);
    mix.licence_label = tmc::LicenceLabel::PersonalNonCommercial;
    mix.tier = tmc::Tier::NotReached;
    const std::string a = make_tone(f.assets(), "model-a", cap, "Lead crunch", "2026-11-21");
    const std::string b = make_tone(f.assets(), "model-b", mix, "", "2026-11-20");  // no name in the card
    const LibraryView v = f.lib().scan();
    CHECK(v.tones.size() == 2);
    CHECK(v.tones[0].sha256 == a);  // newest first
    CHECK_EQ_STR(v.tones[0].name, "Lead crunch");
    CHECK_EQ_STR(v.tones[0].mode_text, "Capture");
    CHECK_EQ_STR(v.tones[0].badge.text, "EXACT CAPTURE");
    CHECK_EQ_STR(v.tones[0].date, "2026-11-21");
    CHECK(!v.tones[0].nc && !v.tones[0].damaged);
    CHECK_EQ_STR(v.tones[1].name, "Tone " + b.substr(0, 8));  // never the file name or the sha alone
    CHECK_EQ_STR(v.tones[1].mode_text, "Mix");
    CHECK_EQ_STR(v.tones[1].badge.text, "NOT REACHED");
    CHECK(v.tones[1].nc);
    CHECK(v.presets.empty() && v.base_models.empty());
    CHECK_EQ_STR(v.tones_empty, "No tones saved in this session. Save a fit to keep it with the session.");
    CHECK_EQ_STR(v.presets_empty, "No presets yet. Save a tone as a preset from the Tone tab.");
    return 0;
}

int test_a_card_that_does_not_read_or_a_model_that_is_gone_is_damaged_and_nc() {
    Folders f;
    const std::string bad(64, 'e');
    put(f.assets() / (bad + ".card.json"), "{not json");
    const std::string gone = sonora::sha256_hex("gone");
    put(f.assets() / (gone + ".card.json"), card_text(tmc::fakes::fake_block(), "Lost", "2026-01-01"));
    const LibraryView v = f.lib().scan();
    CHECK(v.tones.size() == 2);
    for (const ToneRow& r : v.tones) CHECK(r.damaged);
    for (const ToneRow& r : v.tones)
        if (r.sha256 == bad) CHECK(r.nc);  // an unreadable licence is non-commercial (ADR-0011 4.6)
    return 0;
}

int test_files_that_are_not_content_addressed_are_not_listed() {
    Folders f;
    put(f.assets() / "notes.card.json", "{}");
    put(f.assets() / (std::string(64, 'a') + ".card.json.tmp"), "{}");
    CHECK(f.lib().scan().tones.empty());
    return 0;
}

int test_rename_changes_only_the_name() {
    Folders f;
    const std::string sha = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(tmc::Mode::Isolated), "Old", "2026-11-21");
    std::string why;
    CHECK(f.lib().rename_session_tone(sha, "Lead crunch", why));
    const LibraryView v = f.lib().scan();
    CHECK_EQ_STR(v.tones[0].name, "Lead crunch");
    CHECK_EQ_STR(v.tones[0].mode_text, "Isolated");  // the rest of the card is as it was
    CHECK_EQ_STR(v.tones[0].date, "2026-11-21");
    CHECK(fs::exists(f.assets() / (sha + ".nam")) && sonora::sha256_hex(get(f.assets() / (sha + ".nam"))) == sha);
    return 0;
}

int test_names_are_validated_before_anything_is_written() {
    Folders f;
    const std::string sha = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(), "Old", "2026-11-21");
    const std::string before = get(f.assets() / (sha + ".card.json"));
    std::string why;
    CHECK(!f.lib().rename_session_tone(sha, "", why));
    CHECK(!f.lib().rename_session_tone(sha, "   ", why));
    CHECK(!f.lib().rename_session_tone(sha, std::string(49, 'x'), why));
    CHECK_EQ_STR(why, "A name is at most 48 characters.");
    CHECK(!f.lib().rename_session_tone(sha, "bad\nname", why));
    CHECK(!f.lib().rename_session_tone(sha, "\xff\xfe", why));
    CHECK(f.lib().rename_session_tone(sha, std::string(48, 'x'), why));  // 48 is allowed
    CHECK(f.lib().rename_session_tone(sha, "Guitarra \xc3\xa1\xc3\xa9", why));  // code points, not bytes
    CHECK(get(f.assets() / (sha + ".card.json")) != before);
    CHECK(!f.lib().rename_session_tone(std::string(64, 'z'), "x", why));  // not a tone
    return 0;
}

int test_delete_refuses_a_tone_a_plugin_uses() {
    Folders f;
    const std::string sha = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(), "A", "2026-11-21", "eco-a");
    std::string why;
    CHECK(!f.lib().delete_session_tone(sha, {sha}, why));
    CHECK(why.find("A plugin in this session uses this tone") == 0);
    CHECK(fs::exists(f.assets() / (sha + ".nam")) && fs::exists(f.assets() / (sha + ".card.json")));
    CHECK(f.lib().delete_session_tone(sha, {}, why));
    CHECK(f.lib().scan().tones.empty());
    // The model, its eco variant and the card all go.
    std::error_code ec;
    CHECK(fs::is_empty(f.assets(), ec));
    return 0;
}

int test_delete_keeps_an_eco_file_another_tone_names() {
    Folders f;
    const std::string eco = "shared-eco";
    const std::string a = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(), "A", "2026-11-21", eco);
    const std::string b = make_tone(f.assets(), "model-b", tmc::fakes::fake_block(), "B", "2026-11-22", eco);
    std::string why;
    CHECK(f.lib().delete_session_tone(a, {}, why));
    CHECK(fs::exists(f.assets() / (sonora::sha256_hex(eco) + ".nam")));  // B still needs it
    CHECK(f.lib().delete_session_tone(b, {}, why));
    CHECK(!fs::exists(f.assets() / (sonora::sha256_hex(eco) + ".nam")));
    return 0;
}

int test_save_as_preset_copies_the_model_its_card_and_eco_once() {
    Folders f;
    const std::string sha = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(), "Lead", "2026-11-21", "eco-a");
    std::string why;
    CHECK(f.lib().save_as_preset(sha, "", why));
    LibraryView v = f.lib().scan();
    CHECK(v.presets.size() == 1 && v.presets[0].sha256 == sha);
    CHECK_EQ_STR(v.presets[0].name, "Lead");  // the card's name when none is given
    CHECK(fs::exists(f.presets / (sonora::sha256_hex("eco-a") + ".nam")));
    // A second save does not rewrite what is there.
    const auto stamp = fs::last_write_time(f.presets / (sha + ".nam"));
    CHECK(f.lib().save_as_preset(sha, "Lead (copy)", why));
    CHECK(fs::last_write_time(f.presets / (sha + ".nam")) == stamp);
    CHECK_EQ_STR(f.lib().scan().presets[0].name, "Lead (copy)");
    CHECK_EQ_STR(v.presets[0].mode_text, "Isolated");
    CHECK(f.lib().session_tone_name(sha) == "Lead");  // the session's card is untouched
    return 0;
}

int test_a_corrupt_model_is_never_copied() {
    Folders f;
    const std::string sha = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(), "A", "2026-11-21");
    put(f.assets() / (sha + ".nam"), "model-a, replaced");  // the bytes no longer hash to the name
    std::string why;
    CHECK(!f.lib().save_as_preset(sha, "", why));
    CHECK(why.find("does not match its checksum") != std::string::npos);
    CHECK(!fs::exists(f.presets / (sha + ".nam")) && !fs::exists(f.presets / (sha + ".card.json")));
    return 0;
}

int test_load_preset_copies_into_the_session_and_leaves_what_is_there() {
    Folders f;
    const std::string sha = make_tone(f.presets, "model-p", tmc::fakes::fake_block(tmc::Mode::Capture), "Preset one", "2026-10-01");
    std::string why;
    CHECK(f.lib().load_preset(sha, why));
    LibraryView v = f.lib().scan();
    CHECK(v.tones.size() == 1 && v.tones[0].name == "Preset one");
    // Renaming the session's copy does not rename the preset, and a second
    // load does not overwrite the session's card.
    CHECK(f.lib().rename_session_tone(sha, "Renamed here", why));
    CHECK(f.lib().load_preset(sha, why));
    v = f.lib().scan();
    CHECK_EQ_STR(v.tones[0].name, "Renamed here");
    CHECK_EQ_STR(v.presets[0].name, "Preset one");
    CHECK(!f.lib().load_preset(std::string(64, 'f'), why));  // there is no such preset
    return 0;
}

int test_delete_and_rename_work_on_presets_too() {
    Folders f;
    const std::string sha = make_tone(f.presets, "model-p", tmc::fakes::fake_block(), "P", "2026-10-01");
    std::string why;
    CHECK(f.lib().rename_preset(sha, "Q", why));
    CHECK_EQ_STR(f.lib().scan().presets[0].name, "Q");
    CHECK(f.lib().delete_preset(sha, why));
    CHECK(f.lib().scan().presets.empty());
    return 0;
}

int test_base_models() {
    Folders f;
    const std::string good = "base-a-bytes";
    put(f.base / "base-a.nam", good);
    put(f.base / "base-a.card.json",
        "{\"name\":\"Base model A\",\"capture\":{\"architecture\":\"wavenet-feather\"},\"file\":{\"sha256\":\"" +
            sonora::sha256_hex(good) +
            "\"},\"training\":{\"use\":\"distributable\",\"datasets\":[{\"id\":\"x\",\"licence\":\"CC BY 4.0\"}]}}");
    put(f.base / "base-b.nam", "base-b-bytes");
    put(f.base / "base-b.card.json",
        "{\"name\":\"Base model B\",\"capture\":{\"architecture\":\"lstm-1x16\"},\"training\":{\"use\":\"personal_non_commercial\"}}");
    put(f.base / "base-c.nam", "tampered");  // no card: not used
    put(f.base / "base-d.nam", "base-d-bytes");
    put(f.base / "base-d.card.json", "{\"name\":\"Base model D\",\"file\":{\"sha256\":\"" + std::string(64, '0') +
                                         "\"},\"training\":{\"use\":\"distributable\"}}");  // checksum does not match
    const LibraryView v = f.lib().scan();
    CHECK(v.base_models.size() == 4);
    CHECK_EQ_STR(v.base_models[0].name, "Base model A");
    CHECK_EQ_STR(v.base_models[0].architecture, "Full");
    CHECK_EQ_STR(v.base_models[0].trained_on, "Our renders, CC BY 4.0 inputs");
    CHECK(!v.base_models[0].nc && !v.base_models[0].damaged);
    CHECK_EQ_STR(v.base_models[1].architecture, "Eco");
    CHECK_EQ_STR(v.base_models[1].trained_on, "Personal use only");
    CHECK(v.base_models[1].nc);
    CHECK(v.base_models[2].damaged && v.base_models[3].damaged);  // listed, never used
    CHECK(f.lib().usable_base_models() == 2);
    CHECK_EQ_STR(v.base_empty,
                 "No base model installed. Isolated stem and Mix need one. Paired capture needs one for its warm start.");
    return 0;
}

int test_the_asset_health_is_what_the_plugin_would_find() {
    Folders f;
    const std::string sha = make_tone(f.assets(), "model-a", tmc::fakes::fake_block(), "A", "2026-11-21");
    CHECK(f.lib().session_asset_health(sha) == AssetHealth::Ok);
    put(f.assets() / (sha + ".nam"), "model-a, replaced");
    CHECK(f.lib().session_asset_health(sha) == AssetHealth::Damaged);
    fs::remove(f.assets() / (sha + ".nam"));
    CHECK(f.lib().session_asset_health(sha) == AssetHealth::Missing);
    CHECK(f.lib().session_asset_health("not a sha") == AssetHealth::Missing);
    return 0;
}

int test_no_folders_is_an_empty_library() {
    ToneLibrary lib(LibraryPaths{});
    const LibraryView v = lib.scan();
    CHECK(v.base_models.empty() && v.tones.empty() && v.presets.empty() && lib.usable_base_models() == 0);
    std::string why;
    CHECK(!lib.rename_session_tone(std::string(64, 'a'), "x", why));
    CHECK(!lib.save_as_preset(std::string(64, 'a'), "", why));
    return 0;
}

}  // namespace

int test_the_trainers_manifest_library_is_read_by_its_manifest() {
    Folders f;
    // No weights, no manifest: the gate stays shut and says why (held state).
    CHECK(f.lib().usable_base_models() == 0);
    const std::string a = "tube-clean-bytes", b = "tube-lead-bytes";
    put(f.base / "sonora-tube-base-clean.nam", a);
    put(f.base / "sonora-tube-base-lead.nam", "swapped after the manifest was written");
    put(f.base / "manifest.json",
        "{\"schema\":1,\"models\":[{\"id\":\"sonora-tube-base-clean\",\"file\":\"sonora-tube-base-clean.nam\","
        "\"sha256\":\"" + sonora::sha256_hex(a) + "\",\"use\":\"distributable\"},"
        "{\"id\":\"sonora-tube-base-lead\",\"file\":\"sonora-tube-base-lead.nam\",\"sha256\":\"" + sonora::sha256_hex(b) +
        "\",\"use\":\"distributable\"},"
        "{\"id\":\"sonora-tube-base-gone\",\"file\":\"gone.nam\",\"sha256\":\"" + std::string(64, '0') +
        "\",\"use\":\"distributable\"},"
        "{\"id\":\"escape\",\"file\":\"../x.nam\",\"sha256\":\"" + std::string(64, '0') + "\",\"use\":\"distributable\"}]}");
    const LibraryView v = f.lib().scan();
    CHECK(v.base_models.size() == 4);
    int usable = 0;
    for (const BaseModelRow& r : v.base_models) {
        if (!r.damaged) {
            ++usable;
            CHECK_EQ_STR(r.id, "sonora-tube-base-clean");
        }
    }
    CHECK(usable == 1 && f.lib().usable_base_models() == 1);
    // A manifest that does not parse is one damaged row, never zero rows.
    put(f.base / "manifest.json", "{not json");
    CHECK(f.lib().scan().base_models.size() == 1 && f.lib().usable_base_models() == 0);
    // The default base folder is where the trainer reads, when its script is known.
    const fs::path lib = f.root / "repo" / "training" / "base_library";
    std::error_code ec;
    fs::create_directories(lib, ec);
    put(lib / "manifest.json", "{\"schema\":1,\"models\":[]}");
    const std::string train = (f.root / "repo" / "tools" / "train.sh").string();
    ::unsetenv("SONORA_TONEMATCH_BASE_DIR");
    ::setenv("SONORA_TRAIN_SH", train.c_str(), 1);
    CHECK(default_library_paths("").base_dir == lib.string());
    ::setenv("SONORA_TONEMATCH_BASE_DIR", "/elsewhere", 1);
    CHECK(default_library_paths("").base_dir == "/elsewhere");
    ::unsetenv("SONORA_TONEMATCH_BASE_DIR");
    ::unsetenv("SONORA_TRAIN_SH");
    return 0;
}

int main() {
    int rc = 0;
    rc |= test_the_session_list_shows_name_mode_tier_date_and_licence();
    rc |= test_a_card_that_does_not_read_or_a_model_that_is_gone_is_damaged_and_nc();
    rc |= test_files_that_are_not_content_addressed_are_not_listed();
    rc |= test_rename_changes_only_the_name();
    rc |= test_names_are_validated_before_anything_is_written();
    rc |= test_delete_refuses_a_tone_a_plugin_uses();
    rc |= test_delete_keeps_an_eco_file_another_tone_names();
    rc |= test_save_as_preset_copies_the_model_its_card_and_eco_once();
    rc |= test_a_corrupt_model_is_never_copied();
    rc |= test_load_preset_copies_into_the_session_and_leaves_what_is_there();
    rc |= test_delete_and_rename_work_on_presets_too();
    rc |= test_base_models();
    rc |= test_the_trainers_manifest_library_is_read_by_its_manifest();
    rc |= test_the_asset_health_is_what_the_plugin_would_find();
    rc |= test_no_folders_is_an_empty_library();
    if (!rc) std::puts("ui_tone_match tone library: ok");
    return rc;
}

// SPDX-License-Identifier: GPL-3.0-or-later
//
// A Tone Match model held as plugin files (tonematch_plugin_files.h): what
// Apply leaves in a session since the model goes in through the plugin's
// file slots. The state's bytes are the plugin's own format and name no
// "assets/tonematch" path, so the open notices and the NC mark read the
// state's file list. Before this, such a session opened with a lost model,
// or with a personal-use model and no asset folder, and said nothing.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "model_test.h"
#include "sonora/sha256.h"
#include "sonora/session_files/tonematch_assets.h"
#include "sonora/session_files/tonematch_plugin_files.h"

using namespace model_test;
namespace fs = std::filesystem;
namespace sf = sonora::session_files;
using sonora::model::PluginFileRef;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        static int n = 0;
        path = fs::temp_directory_path() /
               ("sonora-tonematch-plugin-files-" + std::to_string(::getpid()) + "-" + std::to_string(n++));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

bool mentions(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string card(const char* label) {
    return std::string("{\"tonematch\": {\"mode\": \"capture\", \"licence_label\": \"") + label + "\"}}";
}

// A file as the host's save leaves it: "Plugin Files/<sha256>/<name>".
PluginFileRef plugin_file(const fs::path& folder, const std::string& name, const std::string& bytes,
                          bool on_disk = true) {
    const std::string sha = sonora::sha256_hex(bytes);
    const std::string rel = "Plugin Files/" + sha + "/" + name;
    if (on_disk) {
        fs::create_directories((folder / rel).parent_path());
        std::ofstream(folder / rel, std::ios::binary) << bytes;
    }
    return PluginFileRef{rel, sha, bytes.size()};
}

// One insert whose state (the plugin's own bytes: no asset path in them)
// names `files`.
sonora::model::Snapshot document_holding(const std::vector<std::vector<PluginFileRef>>& states) {
    sonora::model::Snapshot doc;
    sonora::model::Id id = 7;
    for (const std::vector<PluginFileRef>& files : states) {
        const std::string state = "@prefix state: <http://lv2plug.in/ns/ext/state#> .";
        const std::string sha = sonora::sha256_hex(state);
        sonora::model::InsertMix im;
        im.insert = id++;
        im.state = sonora::model::StateRef{sonora::model::plugin_state_file(sha), sha, state.size(), files};
        doc.mix.inserts.push_back(im);
    }
    return doc;
}

struct Fit {
    std::string bytes, sha;
    explicit Fit(const std::string& b) : bytes(b), sha(sonora::sha256_hex(b)) {}
    std::string nam() const { return sha + ".nam"; }
    std::string card_name() const { return sha + ".card.json"; }
};

int test_a_model_is_known_by_its_card() {
    TempDir tmp;
    const Fit fit("fitted model"), eco("its eco variant"), capture("an amp capture from the library");
    const sonora::model::Snapshot doc = document_holding({
        {plugin_file(tmp.path, fit.nam(), fit.bytes), plugin_file(tmp.path, eco.nam(), eco.bytes),
         plugin_file(tmp.path, fit.card_name(), card("distributable"))},
        // An amp insert: a content-named capture and no card is not Tone Match's.
        {plugin_file(tmp.path, capture.nam(), capture.bytes)},
    });
    const std::vector<sf::ToneMatchPluginModel> models = sf::tonematch_plugin_models(doc);
    CHECK(models.size() == 1);
    CHECK(models[0].sha256 == fit.sha && models[0].nam.sha256 == fit.sha);
    CHECK(mentions(models[0].card.path, fit.card_name()));
    // The Library tab's "in use" question reads the same list.
    CHECK(sf::tonematch_models_named(tmp.path.string(), doc).count(fit.sha) == 1);
    CHECK(sf::tonematch_models_named(tmp.path.string(), doc).count(capture.sha) == 0);
    // Everything there, a card that allows distribution: nothing to say.
    CHECK(sf::tonematch_open_notices(tmp.path.string(), doc).empty());
    return 0;
}

int test_missing_and_corrupt_are_named_at_open() {
    TempDir tmp;
    const Fit gone("a model that was deleted"), rot("a model that was replaced");
    const PluginFileRef rot_ref = plugin_file(tmp.path, rot.nam(), rot.bytes);
    const sonora::model::Snapshot doc = document_holding({
        {plugin_file(tmp.path, gone.nam(), gone.bytes, false),
         plugin_file(tmp.path, gone.card_name(), card("distributable"))},
        {rot_ref, plugin_file(tmp.path, rot.card_name(), card("distributable") + " ")},
    });
    std::ofstream(tmp.path / rot_ref.path, std::ios::binary | std::ios::trunc) << "a model that was REPLACED";
    const std::vector<std::string> lines = sf::tonematch_open_notices(tmp.path.string(), doc);
    CHECK(lines.size() == 2);
    CHECK(mentions(lines[0], gone.sha.substr(0, 12)) && mentions(lines[0], "is missing"));
    CHECK(mentions(lines[1], rot.sha.substr(0, 12)) && mentions(lines[1], "does not match"));
    for (const std::string& l : lines) CHECK(mentions(l, "passes audio through") && mentions(l, "Library"));
    return 0;
}

int test_nc_mark_from_the_card_in_plugin_files() {
    TempDir tmp;
    const Fit own("our own fit"), personal("a personal fit"), lost("a fit whose card is gone");
    const std::vector<PluginFileRef> clean = {plugin_file(tmp.path, own.nam(), own.bytes),
                                              plugin_file(tmp.path, own.card_name(), card("distributable"))};
    CHECK(!sf::session_has_nc_plugin_model(tmp.path.string(), document_holding({clean})));

    const sonora::model::Snapshot nc = document_holding(
        {clean,
         {plugin_file(tmp.path, personal.nam(), personal.bytes),
          plugin_file(tmp.path, personal.card_name(), card("personal_non_commercial"))}});
    CHECK(sf::session_has_nc_plugin_model(tmp.path.string(), nc));
    // No "assets/tonematch" folder in this session: the mark comes from here.
    CHECK(!sf::session_has_nc_asset(tmp.path.string()));
    const std::vector<std::string> lines = sf::tonematch_open_notices(tmp.path.string(), nc);
    CHECK(lines.size() == 1 && mentions(lines[0], "non-commercial"));

    // Unclear means excluded: a card that is not on disk reads as NC.
    const sonora::model::Snapshot unreadable = document_holding(
        {{plugin_file(tmp.path, lost.nam(), lost.bytes),
          plugin_file(tmp.path, lost.card_name(), card("distributable") + "  ", false)}});
    CHECK(sf::session_has_nc_plugin_model(tmp.path.string(), unreadable));
    return 0;
}

}  // namespace

int main() {
    int fails = 0;
    fails += test_a_model_is_known_by_its_card();
    fails += test_missing_and_corrupt_are_named_at_open();
    fails += test_nc_mark_from_the_card_in_plugin_files();
    if (fails == 0) std::printf("session_tonematch_plugin_files: ok\n");
    return fails == 0 ? 0 : 1;
}

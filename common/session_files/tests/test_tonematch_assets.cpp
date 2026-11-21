// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match models travel with the session (ADR-0323 §2, plan
// ai.tone_match_neural §4, slice N2b): Save As and Save Copy In copy
// "assets/tonematch/" verified by content address, never rewrite a model
// already there and never copy a corrupt one; rotated backups and saves
// leave the assets alone; a copy killed midway leaves no partial asset; at
// open a missing or corrupt model is named and an NC model marks the
// session.
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "model_test.h"
#include "sonora/model/session_file.h"
#include "sonora/sha256.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_files/tonematch_assets.h"

using namespace model_test;
using sonora::session_files::SaveAsReport;
using sonora::session_files::SessionFolder;
namespace fs = std::filesystem;
namespace sf = sonora::session_files;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        static int n = 0;
        path = fs::temp_directory_path() /
               ("sonora-tonematch-assets-" + std::to_string(::getpid()) + "-" + std::to_string(n++));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

void write(const fs::path& p, const std::string& bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << bytes;
}

bool mentions(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

ino_t inode(const fs::path& p) {
    struct stat s {};
    return ::stat(p.c_str(), &s) == 0 ? s.st_ino : 0;
}

// A model's bytes and the name they make.
struct Model {
    std::string bytes;
    std::string sha;
    explicit Model(const std::string& b) : bytes(b), sha(sonora::sha256_hex(b)) {}
    std::string nam() const { return sha + ".nam"; }
    std::string card() const { return sha + ".card.json"; }
    std::string rel() const { return std::string(sf::kToneMatchAssetDir) + "/" + nam(); }
};

std::string card(const char* label) {
    return std::string("{\"tonematch\": {\"mode\": \"capture\", \"licence_label\": \"") + label + "\"}}";
}

fs::path asset_dir(const fs::path& folder) { return folder / sf::kToneMatchAssetDir; }

// A session with one plugin state naming `models`, written in `folder`.
sonora::model::Snapshot document_naming(const fs::path& folder, const std::vector<Model>& models) {
    std::string state = "{\"version\":1,\"model\":{";
    for (const Model& m : models) state += "\"path\":\"" + m.rel() + "\",";
    state += "}}";
    const std::string sha = sonora::sha256_hex(state);
    write(folder / sonora::model::plugin_state_file(sha), state);
    sonora::model::Snapshot doc;
    sonora::model::InsertMix im;
    im.insert = 7;
    im.state = sonora::model::StateRef{sonora::model::plugin_state_file(sha), sha, state.size(), {}};
    doc.mix.inserts.push_back(im);
    return doc;
}

bool sync_ok(const std::string&) { return true; }

int test_names_and_references() {
    const Model m("model bytes");
    std::string sha;
    CHECK(sf::tonematch_asset_name(m.nam(), false, &sha) && sha == m.sha);
    CHECK(sf::tonematch_asset_name(m.card(), true));
    CHECK(!sf::tonematch_asset_name(m.card(), false));
    CHECK(!sf::tonematch_asset_name(m.nam() + ".tmp", false));
    CHECK(!sf::tonematch_asset_name("ABC.nam", false));
    std::string upper = m.sha;
    upper[0] = 'A';
    CHECK(!sf::tonematch_asset_name(upper + ".nam", false));

    const Model e("eco bytes");
    const std::string state = "{\"model\":{\"path\":\"" + m.rel() + "\",\"eco_path\":\"/abs/session/" + e.rel() +
                              "\"},\"x\":\"assets/tonematch/short.nam\"}";
    const std::set<std::string> refs = sf::tonematch_references(state);
    CHECK(refs.size() == 2 && refs.count(m.sha) == 1 && refs.count(e.sha) == 1);
    CHECK(sf::tonematch_references("assets/tonematch/").empty());
    return 0;
}

// The copy: verified models and their cards, nothing else; a second copy
// rewrites nothing; a corrupt source model is refused, a corrupt
// destination one replaced by the verified bytes.
int test_copy_verifies_and_never_rewrites() {
    TempDir tmp;
    const fs::path from = tmp.path / "A";
    const fs::path to = tmp.path / "B";
    const Model good("a fitted model"), eco("its eco variant"), bad("what the name promised");
    write(asset_dir(from) / good.nam(), good.bytes);
    write(asset_dir(from) / good.card(), card("distributable"));
    write(asset_dir(from) / eco.nam(), eco.bytes);
    write(asset_dir(from) / bad.nam(), "bytes changed since");
    write(asset_dir(from) / (good.nam() + ".tmp"), "an interrupted import");
    write(asset_dir(from) / "notes.txt", "not an asset");
    write(tmp.path / "outside.nam", good.bytes);
    fs::create_symlink(tmp.path / "outside.nam", asset_dir(from) / (std::string(64, 'a') + ".nam"));
    fs::create_directories(to);

    sf::ToneMatchCopyReport rep;
    std::string why;
    bool made = false;
    CHECK(sf::copy_tonematch_assets(from.string(), to.string(), sync_ok, rep, why, &made));
    CHECK(made);
    CHECK(rep.copied == 3 && rep.present == 0);
    CHECK(rep.refused.size() == 2);   // the corrupt model and the symlink
    CHECK(read(asset_dir(to) / good.nam()) == good.bytes);
    CHECK(read(asset_dir(to) / good.card()) == card("distributable"));
    CHECK(read(asset_dir(to) / eco.nam()) == eco.bytes);
    CHECK(!fs::exists(asset_dir(to) / bad.nam()));
    CHECK(!fs::exists(asset_dir(to) / (good.nam() + ".tmp")));
    CHECK(!fs::exists(asset_dir(to) / "notes.txt"));
    CHECK(!fs::exists(asset_dir(to) / (std::string(64, 'a') + ".nam")));

    // Again: everything is there with its bytes; nothing is rewritten.
    const ino_t before = inode(asset_dir(to) / good.nam());
    CHECK(sf::copy_tonematch_assets(from.string(), to.string(), sync_ok, rep, why, &made));
    CHECK(!made);
    CHECK(rep.copied == 0 && rep.present == 3);
    CHECK(inode(asset_dir(to) / good.nam()) == before);

    // A card already there with other bytes is kept, the source's refused.
    write(asset_dir(to) / good.card(), card("personal_non_commercial"));
    CHECK(sf::copy_tonematch_assets(from.string(), to.string(), sync_ok, rep, why));
    CHECK(read(asset_dir(to) / good.card()) == card("personal_non_commercial"));
    bool card_refused = false;
    for (const std::string& r : rep.refused) card_refused = card_refused || mentions(r, good.card());
    CHECK(card_refused);

    // A model under its name with other bytes is no model: replaced whole.
    write(asset_dir(to) / eco.nam(), "torn");
    CHECK(sf::copy_tonematch_assets(from.string(), to.string(), sync_ok, rep, why));
    CHECK(read(asset_dir(to) / eco.nam()) == eco.bytes);

    // Nothing to copy: no folder made.
    const fs::path empty = tmp.path / "Empty";
    fs::create_directories(empty);
    CHECK(sf::copy_tonematch_assets(empty.string(), (tmp.path / "C").string(), sync_ok, rep, why, &made));
    CHECK(!made && !fs::exists(tmp.path / "C"));
    return 0;
}

// A destination that will not sync fails the copy: the caller (Save As)
// takes the folder back rather than name a model the medium may not hold.
int test_unsynced_destination_fails() {
    TempDir tmp;
    const Model m("model");
    write(asset_dir(tmp.path / "A") / m.nam(), m.bytes);
    sf::ToneMatchCopyReport rep;
    std::string why;
    CHECK(!sf::copy_tonematch_assets((tmp.path / "A").string(), (tmp.path / "B").string(),
                                     [](const std::string&) { return false; }, rep, why));
    CHECK(mentions(why, "cannot sync"));
    return 0;
}

// A copier killed at any point leaves whole models or none: a child killed
// in the directory sync (after its renames) leaves whole files, and a
// ".tmp" left by one killed mid-file is no model to any reader and is swept
// by the next copy.
int test_kill_mid_copy_leaves_no_partial_asset() {
    TempDir tmp;
    const fs::path from = tmp.path / "A";
    const fs::path to = tmp.path / "B";
    const Model m(std::string(300000, 'x'));
    write(asset_dir(from) / m.nam(), m.bytes);
    const pid_t child = ::fork();
    CHECK(child >= 0);
    if (child == 0) {
        sf::ToneMatchCopyReport rep;
        std::string why;
        sf::copy_tonematch_assets(from.string(), to.string(),
                                  [](const std::string&) -> bool { ::raise(SIGKILL); return true; }, rep, why);
        ::_exit(0);
    }
    int status = 0;
    CHECK(::waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    for (const auto& e : fs::directory_iterator(asset_dir(to))) {
        const std::string name = e.path().filename().string();
        CHECK(name == m.nam());
        CHECK(read(e.path()) == m.bytes);
    }

    // Killed mid-file: only the ".tmp" exists.
    fs::remove(asset_dir(to) / m.nam());
    write(asset_dir(to) / (m.nam() + ".tmp"), m.bytes.substr(0, 1000));
    const std::set<std::string> named{m.sha};
    const auto issues = sf::check_tonematch_assets(to.string(), named);
    CHECK(issues.size() == 1 && issues[0].fault == sf::ToneMatchAssetFault::Missing);
    sf::ToneMatchCopyReport rep;
    std::string why;
    CHECK(sf::copy_tonematch_assets(from.string(), to.string(), sync_ok, rep, why));
    CHECK(!fs::exists(asset_dir(to) / (m.nam() + ".tmp")));
    CHECK(read(asset_dir(to) / m.nam()) == m.bytes);
    CHECK(sf::check_tonematch_assets(to.string(), named).empty());
    return 0;
}

// Save As and Save Copy In take the models along, with media or not; a
// corrupt one is not copied and the caution names it; the source is only
// read.
int test_save_as_copies_assets() {
    TempDir tmp;
    const fs::path src = tmp.path / "Old";
    History h{new_session(settings())};
    std::string bytes, error;
    serialize(h.current(), WriteInfo{"test", 3}, bytes, error);
    write(src / "Old.sonora", bytes);
    const Model good("fit one"), bad("fit two");
    write(asset_dir(src) / good.nam(), good.bytes);
    write(asset_dir(src) / good.card(), card("distributable"));
    write(asset_dir(src) / bad.nam(), "rotted");

    for (const bool media : {true, false}) {
        const fs::path file = tmp.path / (media ? "New" : "Copy") / (media ? "New.sonora" : "Copy.sonora");
        SessionFolder f;
        std::string why, caution;
        SaveAsReport report;
        CHECK(f.save_as(file.string(), bytes, h.current(), src.string(), media, why, caution, &report));
        const fs::path to = file.parent_path();
        CHECK(read(asset_dir(to) / good.nam()) == good.bytes);
        CHECK(read(asset_dir(to) / good.card()) == card("distributable"));
        CHECK(!fs::exists(asset_dir(to) / bad.nam()));
        CHECK(report.assets_copied == 2 && report.assets_refused.size() == 1);
        CHECK(mentions(caution, "Tone Match asset not copied") && mentions(caution, bad.nam()));
    }
    CHECK(read(asset_dir(src) / bad.nam()) == "rotted");
    return 0;
}

// A failed Save As takes back the assets it copied: a medium that will not
// sync fails at the assets, and the empty folder that was there is empty
// again.
int test_failed_save_as_takes_assets_back() {
    TempDir tmp;
    const fs::path src = tmp.path / "Old";
    History h{new_session(settings())};
    std::string bytes, error;
    serialize(h.current(), WriteInfo{"test", 3}, bytes, error);
    const Model m("fit");
    write(asset_dir(src) / m.nam(), m.bytes);
    const fs::path empty = tmp.path / "Empty";
    fs::create_directories(empty);
    SessionFolder f([](const std::string&) { return false; });
    std::string why, caution;
    CHECK(!f.save_as((empty / "E.sonora").string(), bytes, h.current(), src.string(), false, why, caution));
    CHECK(mentions(why, "cannot sync"));
    CHECK(fs::is_empty(empty));
    CHECK(read(asset_dir(src) / m.nam()) == m.bytes);
    return 0;
}

// Saves and their rotated backups live in the same folder: they never
// touch, prune or rewrite an asset, so a backup restored still finds its
// model.
int test_saves_and_backups_keep_assets() {
    TempDir tmp;
    const fs::path folder = tmp.path / "Mix";
    const fs::path file = folder / "Mix.sonora";
    const Model m("fit");
    write(asset_dir(folder) / m.nam(), m.bytes);
    const ino_t before = inode(asset_dir(folder) / m.nam());
    History h{new_session(settings())};
    SessionFolder f;
    f.set_backups(2);
    std::string why, caution;
    for (int i = 0; i < 4; ++i) {
        SetSettings s{h.current().settings};
        s.settings.name = "Mix " + std::to_string(i);
        h.apply(s, why);
        std::string bytes, error;
        serialize(h.current(), WriteInfo{"test", static_cast<std::uint64_t>(i + 1)}, bytes, error);
        CHECK(f.save(file.string(), bytes, h.current(), why, caution));
        f.clean(caution);
    }
    CHECK(fs::exists(folder / sf::kBackupsDir));
    CHECK(read(asset_dir(folder) / m.nam()) == m.bytes);
    CHECK(inode(asset_dir(folder) / m.nam()) == before);
    return 0;
}

// At open: the models the plugin states name, missing or corrupt, each
// named; a model there with its bytes says nothing.
int test_open_notices_name_missing_and_corrupt() {
    TempDir tmp;
    const fs::path folder = tmp.path / "S";
    const Model ok("present"), gone("missing"), rot("corrupt");
    write(asset_dir(folder) / ok.nam(), ok.bytes);
    write(asset_dir(folder) / ok.card(), card("distributable"));
    write(asset_dir(folder) / rot.nam(), "not what it was");
    write(asset_dir(folder) / rot.card(), card("distributable"));
    const sonora::model::Snapshot doc = document_naming(folder, {ok, gone, rot});
    CHECK(sf::tonematch_models_named(folder.string(), doc).size() == 3);

    const std::vector<std::string> lines = sf::tonematch_open_notices(folder.string(), doc);
    CHECK(lines.size() == 2);
    bool said_gone = false, said_rot = false;
    for (const std::string& l : lines) {
        said_gone = said_gone || (mentions(l, gone.rel()) && mentions(l, "missing"));
        said_rot = said_rot || (mentions(l, rot.rel()) && mentions(l, "corrupt"));
        CHECK(!mentions(l, ok.sha));
        CHECK(mentions(l, "passes audio through"));
    }
    CHECK(said_gone && said_rot);

    // A state file that cannot be read names nothing here.
    sonora::model::Snapshot lost = doc;
    lost.mix.inserts[0].state->file = "Plugin State/" + std::string(64, 'b') + ".state";
    CHECK(sf::tonematch_open_notices(folder.string(), lost).empty());
    return 0;
}

// The NC mark: a personal-non-commercial card, an unreadable or absent
// card, or an unknown label marks the session; only "distributable" does
// not. The mark is a notice, never a refusal.
int test_nc_mark() {
    TempDir tmp;
    const fs::path folder = tmp.path / "S";
    CHECK(!sf::session_has_nc_asset(folder.string()));
    const Model a("clean fit");
    write(asset_dir(folder) / a.nam(), a.bytes);
    write(asset_dir(folder) / a.card(), card("distributable"));
    CHECK(!sf::session_has_nc_asset(folder.string()));
    const sonora::model::Snapshot doc = document_naming(folder, {a});
    CHECK(sf::tonematch_open_notices(folder.string(), doc).empty());

    const Model b("personal fit");
    write(asset_dir(folder) / b.nam(), b.bytes);
    write(asset_dir(folder) / b.card(), card("personal_non_commercial"));
    CHECK(sf::session_has_nc_asset(folder.string()));
    const std::vector<std::string> lines = sf::tonematch_open_notices(folder.string(), doc);
    CHECK(lines.size() == 1 && mentions(lines[0], "non-commercial"));

    write(asset_dir(folder) / b.card(), card("something_else"));
    CHECK(sf::session_has_nc_asset(folder.string()));
    fs::remove(asset_dir(folder) / b.card());
    CHECK(sf::session_has_nc_asset(folder.string()));
    fs::remove(asset_dir(folder) / b.nam());
    CHECK(!sf::session_has_nc_asset(folder.string()));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_names_and_references);
    t(test_copy_verifies_and_never_rewrites);
    t(test_unsynced_destination_fails);
    t(test_kill_mid_copy_leaves_no_partial_asset);
    t(test_save_as_copies_assets);
    t(test_failed_save_as_takes_assets_back);
    t(test_saves_and_backups_keep_assets);
    t(test_open_notices_name_missing_and_corrupt);
    t(test_nc_mark);
    if (failed != 0) {
        std::fprintf(stderr, "session_tonematch_assets: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("session_tonematch_assets: %d passed\n", run);
    return 0;
}

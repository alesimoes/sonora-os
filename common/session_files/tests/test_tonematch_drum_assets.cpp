// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum assets travel with the session (ADR-0325 §2, plan
// ai.tone_match_drums_neural slice D2b): the drum Timbre model, its card and
// the reserved Voice pair (<sha>.voice.json + <sha>.wav) are copied by Save
// As and Save Copy In verified by content address; a copy failing midway or
// killed midway leaves no partial asset; at open a missing or corrupt Voice
// file is named; a non-commercial separator on a drum card marks the
// session NC.
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

#include "model_test.h"
#include "sonora/model/session_file.h"
#include "sonora/sha256.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_files/tonematch_asset_kinds.h"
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
               ("sonora-tonematch-drum-assets-" + std::to_string(::getpid()) + "-" + std::to_string(n++));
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

fs::path asset_dir(const fs::path& folder) { return folder / sf::kToneMatchAssetDir; }

// One content-addressed file: its bytes and the name they make.
struct Asset {
    std::string bytes;
    std::string name;
    Asset(const std::string& b, const char* suffix) : bytes(b), name(sonora::sha256_hex(b) + suffix) {}
    std::string sha() const { return name.substr(0, 64); }
    std::string rel() const { return std::string(sf::kToneMatchAssetDir) + "/" + name; }
};

// A drum session's assets: Timbre model + card, Voice + render.
struct Drum {
    Asset timbre{"drum timbre weights", ".nam"};
    Asset voice{"{\"version\":1,\"class\":\"kick\"}", ".voice.json"};
    Asset wav{std::string(4000, '\x01'), ".wav"};
    std::string card_name() const { return timbre.sha() + ".card.json"; }

    void put(const fs::path& folder, const std::string& card) const {
        for (const Asset* a : {&timbre, &voice, &wav}) write(asset_dir(folder) / a->name, a->bytes);
        write(asset_dir(folder) / card_name(), card);
    }
    // The ADR-0325 §3 state shape, as the plugin writes it.
    std::string state() const {
        return "{\"version\":1,\"class\":\"kick\",\"timbre\":{\"sha256\":\"" + timbre.sha() + "\",\"path\":\"" +
               timbre.rel() + "\",\"architecture\":\"feather\"},\"voice\":{\"sha256\":\"" + voice.sha() +
               "\",\"path\":\"" + voice.rel() + "\",\"wav_sha256\":\"" + wav.sha() + "\",\"wav_path\":\"" +
               wav.rel() + "\"},\"params\":{}}";
    }
};

std::string drum_card(const char* label, const char* separator_licence) {
    return std::string("{\"tonematch\": {\"mode\": \"mix\", \"licence_label\": \"") + label +
           "\"}, \"tonematch_drum\": {\"class\": \"kick\", \"hits_used\": 8, \"separators\": [{\"id\": \"hpss\", "
           "\"licence\": \"own\"}, {\"id\": \"stems\", \"licence\": \"" +
           separator_licence + "\"}], \"blend\": 0.0}}";
}

sonora::model::Snapshot document_with_state(const fs::path& folder, const std::string& state) {
    const std::string sha = sonora::sha256_hex(state);
    write(folder / sonora::model::plugin_state_file(sha), state);
    sonora::model::Snapshot doc;
    sonora::model::InsertMix im;
    im.insert = 3;
    im.state = sonora::model::StateRef{sonora::model::plugin_state_file(sha), sha, state.size(), {}};
    doc.mix.inserts.push_back(im);
    return doc;
}

bool sync_ok(const std::string&) { return true; }

int test_kinds_and_references() {
    const Drum d;
    sf::ToneMatchAssetKind kind = sf::ToneMatchAssetKind::Model;
    std::string sha;
    CHECK(sf::tonematch_asset_kind(d.voice.name, &kind, &sha) && kind == sf::ToneMatchAssetKind::Voice &&
          sha == d.voice.sha());
    CHECK(sf::tonematch_asset_kind(d.wav.name, &kind) && kind == sf::ToneMatchAssetKind::VoiceRender);
    CHECK(sf::tonematch_asset_kind(d.card_name(), &kind) && kind == sf::ToneMatchAssetKind::Card);
    CHECK(!sf::tonematch_asset_kind(d.wav.name + ".tmp"));
    CHECK(!sf::tonematch_asset_kind(d.voice.sha() + ".json"));
    CHECK(!sf::tonematch_asset_name(d.voice.name, false));

    const std::set<std::string> files = sf::tonematch_referenced_files(d.state());
    CHECK(files == (std::set<std::string>{d.timbre.name, d.voice.name, d.wav.name}));
    CHECK(sf::tonematch_references(d.state()) == std::set<std::string>{d.timbre.sha()});
    return 0;
}

// Save As and Save Copy In take every drum asset; a second copy rewrites
// nothing; a corrupt render is refused and named, never copied.
int test_save_as_and_copy_in_copy_drum_assets() {
    TempDir tmp;
    const fs::path src = tmp.path / "Old";
    History h{new_session(settings())};
    std::string bytes, error;
    serialize(h.current(), WriteInfo{"test", 3}, bytes, error);
    write(src / "Old.sonora", bytes);
    const Drum d;
    d.put(src, drum_card("distributable", "CC-BY-4.0"));
    const Asset rot(std::string(10, '\x02'), ".wav");
    write(asset_dir(src) / rot.name, "rendered again, other bytes");

    for (const bool media : {true, false}) {
        const fs::path file = tmp.path / (media ? "New" : "Copy") / (media ? "New.sonora" : "Copy.sonora");
        SessionFolder f;
        std::string why, caution;
        SaveAsReport report;
        CHECK(f.save_as(file.string(), bytes, h.current(), src.string(), media, why, caution, &report));
        const fs::path to = file.parent_path();
        for (const Asset* a : {&d.timbre, &d.voice, &d.wav}) CHECK(read(asset_dir(to) / a->name) == a->bytes);
        CHECK(read(asset_dir(to) / d.card_name()) == drum_card("distributable", "CC-BY-4.0"));
        CHECK(!fs::exists(asset_dir(to) / rot.name));
        CHECK(report.assets_copied == 4 && report.assets_refused.size() == 1);
        CHECK(mentions(caution, "Tone Match asset not copied") && mentions(caution, rot.name));

        sf::ToneMatchCopyReport again;
        CHECK(sf::copy_tonematch_assets(src.string(), to.string(), sync_ok, again, why));
        CHECK(again.copied == 0 && again.present == 4);
    }
    return 0;
}

// A copy whose destination fails midway reports it, and a Save As that
// fails at the assets takes back everything it copied.
int test_failure_midway() {
    TempDir tmp;
    const fs::path src = tmp.path / "Old";
    const Drum d;
    d.put(src, drum_card("distributable", "own"));

    // The render cannot be written: a non-empty folder squats on its
    // ".tmp", which neither the copy's remove nor the sweep takes.
    const fs::path to = tmp.path / "B";
    write(asset_dir(to) / (d.wav.name + ".tmp") / "squat", "x");
    sf::ToneMatchCopyReport rep;
    std::string why;
    CHECK(!sf::copy_tonematch_assets(src.string(), to.string(), sync_ok, rep, why));
    CHECK(mentions(why, d.wav.name));
    CHECK(!fs::exists(asset_dir(to) / d.wav.name));

    History h{new_session(settings())};
    std::string bytes, error;
    serialize(h.current(), WriteInfo{"test", 3}, bytes, error);
    const fs::path empty = tmp.path / "Empty";
    fs::create_directories(empty);
    SessionFolder f([](const std::string&) { return false; });
    std::string caution;
    CHECK(!f.save_as((empty / "E.sonora").string(), bytes, h.current(), src.string(), false, why, caution));
    CHECK(fs::is_empty(empty));
    CHECK(read(asset_dir(src) / d.voice.name) == d.voice.bytes);
    return 0;
}

// Killed after its renames (in the directory sync) the copier leaves whole
// assets; killed mid-file it leaves a ".tmp" no reader takes for a Voice,
// swept by the next copy.
int test_kill_mid_copy() {
    TempDir tmp;
    const fs::path from = tmp.path / "A";
    const fs::path to = tmp.path / "B";
    const Asset voice("{\"version\":1}", ".voice.json");
    const Asset wav(std::string(400000, 'w'), ".wav");
    write(asset_dir(from) / voice.name, voice.bytes);
    write(asset_dir(from) / wav.name, wav.bytes);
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
        CHECK(name == voice.name || name == wav.name);
        CHECK(read(e.path()) == (name == wav.name ? wav.bytes : voice.bytes));
    }

    fs::remove(asset_dir(to) / wav.name);
    write(asset_dir(to) / (wav.name + ".tmp"), wav.bytes.substr(0, 1000));
    const std::set<std::string> named{wav.name};
    const auto issues = sf::check_tonematch_asset_files(to.string(), named);
    CHECK(issues.size() == 1 && issues[0].fault == sf::ToneMatchAssetFault::Missing && issues[0].file == wav.name);
    sf::ToneMatchCopyReport rep;
    std::string why;
    CHECK(sf::copy_tonematch_assets(from.string(), to.string(), sync_ok, rep, why));
    CHECK(!fs::exists(asset_dir(to) / (wav.name + ".tmp")));
    CHECK(sf::check_tonematch_asset_files(to.string(), named).empty());
    return 0;
}

// At open: a missing Voice and a corrupt render are each named by file; the
// model there with its bytes says nothing.
int test_open_names_missing_and_corrupt_voice() {
    TempDir tmp;
    const fs::path folder = tmp.path / "S";
    const Drum d;
    d.put(folder, drum_card("distributable", "own"));
    const sonora::model::Snapshot doc = document_with_state(folder, d.state());
    CHECK(sf::tonematch_open_notices(folder.string(), doc).empty());

    fs::remove(asset_dir(folder) / d.voice.name);
    write(asset_dir(folder) / d.wav.name, "torn render");
    const std::vector<std::string> lines = sf::tonematch_open_notices(folder.string(), doc);
    CHECK(lines.size() == 2);
    bool said_gone = false, said_rot = false;
    for (const std::string& l : lines) {
        said_gone = said_gone || (mentions(l, d.voice.rel()) && mentions(l, "missing"));
        said_rot = said_rot || (mentions(l, d.wav.rel()) && mentions(l, "corrupt"));
        CHECK(!mentions(l, d.timbre.name));
    }
    CHECK(said_gone && said_rot);

    // The Timbre model missing: the plugin passes audio through.
    fs::remove(asset_dir(folder) / d.timbre.name);
    bool said_model = false;
    for (const std::string& l : sf::tonematch_open_notices(folder.string(), doc))
        said_model = said_model || (mentions(l, d.timbre.rel()) && mentions(l, "passes audio through"));
    CHECK(said_model);
    return 0;
}

// NC: a non-commercial or unclear separator on a drum card marks the
// session even under a "distributable" label; permissive ones do not.
int test_nc_from_separator() {
    CHECK(!sf::tonematch_card_non_commercial(drum_card("distributable", "CC-BY-4.0")));
    CHECK(sf::tonematch_card_non_commercial(drum_card("distributable", "CC-BY-NC-4.0")));
    CHECK(sf::tonematch_card_non_commercial(drum_card("distributable", "unclear")));
    CHECK(sf::tonematch_card_non_commercial(drum_card("personal_non_commercial", "CC-BY-NC-SA-4.0")));
    CHECK(sf::tonematch_card_non_commercial("{\"tonematch_drum\": {}}"));

    TempDir tmp;
    const fs::path folder = tmp.path / "S";
    const Drum d;
    d.put(folder, drum_card("distributable", "own"));
    CHECK(!sf::session_has_nc_asset(folder.string()));
    write(asset_dir(folder) / d.card_name(), drum_card("personal_non_commercial", "research-only"));
    CHECK(sf::session_has_nc_asset(folder.string()));
    const sonora::model::Snapshot doc = document_with_state(folder, d.state());
    const std::vector<std::string> lines = sf::tonematch_open_notices(folder.string(), doc);
    CHECK(lines.size() == 1 && mentions(lines[0], "non-commercial"));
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
    t(test_kinds_and_references);
    t(test_save_as_and_copy_in_copy_drum_assets);
    t(test_failure_midway);
    t(test_kill_mid_copy);
    t(test_open_names_missing_and_corrupt_voice);
    t(test_nc_from_separator);
    if (failed != 0) {
        std::fprintf(stderr, "session_tonematch_drum_assets: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("session_tonematch_drum_assets: %d passed\n", run);
    return 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Restore from autosave (ADR-0303, protocol 105): the restore Load, its
// reply's time and DiscardAutosave round-trip through the codec; a Load
// without the flag is protocol 104's byte for byte and opens as before; a
// decoder without options never opens a restore Load as a plain one; the
// settings carry autosave_keep; and the fake engine restores from its
// scripted autosave and reverts to the file's bytes.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/api/autosave_restore.h"
#include "sonora/api/engine_settings.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "sonora/model/session_file.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;
namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

void a_load_without_the_flag_is_unchanged() {
    CHECK(kProtocolVersion == 105);
    const std::string old = wire::encode_load("/s/A/A.sonora", "{}");
    CHECK(wire::encode_load("/s/A/A.sonora", "{}", LoadOptions{}) == old);
    CHECK(old == std::string("/s/A/A.sonora\0{}", 16));
    std::string file, error;
    std::string_view load;
    LoadOptions options;
    options.restore_autosave = true;
    CHECK(wire::decode_load(old, file, load, options, error));
    CHECK(file == "/s/A/A.sonora" && load == "{}" && !options.restore_autosave);
    // New session, unsaved folder and template Loads keep their meaning too.
    const std::string fresh = wire::encode_load("", "{}");
    CHECK(wire::decode_load(fresh, file, load, options, error) && file.empty());
    const std::string tpl = wire::encode_load(std::string(kLoadTemplatePrefix) + "/t/T.sonora", "{}");
    CHECK(wire::decode_load(tpl, file, load, options, error) && !options.restore_autosave);
    CHECK(file == std::string(kLoadTemplatePrefix) + "/t/T.sonora");
}

void a_restore_load_round_trips() {
    LoadOptions restore;
    restore.restore_autosave = true;
    ModelRequest m;
    m.seq = 7;
    m.action = ModelAction::Load;
    m.op = wire::encode_load("/s/A/A.sonora", std::string("{\0}", 3), restore);
    std::string bytes, error;
    wire::encode(m, bytes);
    ModelRequest back;
    CHECK(wire::decode(bytes, back, error) && back.action == ModelAction::Load);
    std::string file;
    std::string_view load;
    LoadOptions options;
    CHECK(wire::decode_load(back.op, file, load, options, error));
    CHECK(options.restore_autosave && file == "/s/A/A.sonora" && load == std::string("{\0}", 3));
    // A decoder that takes no options refuses it rather than opening the
    // file without the restore asked for.
    CHECK(!wire::decode_load(back.op, file, load, error));
    CHECK(mentions(error, "restore from autosave"));
}

void a_restore_names_a_saved_file() {
    LoadOptions restore;
    restore.restore_autosave = true;
    std::string file, error;
    std::string_view load;
    LoadOptions options;
    for (const std::string& path :
         {std::string(), std::string("A.sonora"),
          std::string(kLoadTemplatePrefix) + "/t/T.sonora"}) {
        CHECK(!wire::decode_load(wire::encode_load(path, "{}", restore), file, load, options,
                                 error));
        CHECK(mentions(error, "absolute path"));
        CHECK(!options.restore_autosave);
    }
    const std::string long_path = "/" + std::string(wire::kMaxSavePath, 'a');
    CHECK(!wire::decode_load(wire::encode_load(long_path, "{}", restore), file, load, options,
                             error));
    CHECK(mentions(error, "over"));
}

void the_reply_carries_the_autosave_time() {
    CommandReply r;
    r.seq = 9;
    r.restored_from_autosave_at = 1795600000123ull;
    std::string bytes, error;
    wire::encode(r, bytes);
    CommandReply back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.seq == 9 && back.restored_from_autosave_at == 1795600000123ull);
    CommandReply plain;
    CHECK(plain.restored_from_autosave_at == 0);
    // Cut short by the new field: refused, never read as 0.
    CHECK(!wire::decode(bytes.substr(0, bytes.size() - 1), back, error));
}

void discard_autosave_round_trips() {
    CHECK(static_cast<uint32_t>(ModelAction::DiscardAutosave) == 9);
    ModelRequest m;
    m.seq = 3;
    m.action = ModelAction::DiscardAutosave;
    std::string bytes, error;
    wire::encode(m, bytes);
    ModelRequest back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.action == ModelAction::DiscardAutosave && back.op.empty());
}

void settings_carry_autosave_keep() {
    EngineSettings defaults;
    CHECK(defaults.autosave_keep == 5);
    EngineSettingsSet set;
    set.seq = 2;
    set.settings.autosave_keep = 12;
    std::string bytes, error, why;
    wire::encode(set, bytes);
    EngineSettingsSet back;
    CHECK(wire::decode(bytes, back, error) && back.settings.autosave_keep == 12);
    CHECK(back.settings == set.settings && back.settings != defaults);
    CHECK(!wire::decode(bytes.substr(0, bytes.size() - 4), back, error));
    EngineSettings s;
    s.autosave_keep = 0;
    CHECK(validate(s, why) == SettingsRefusal::None);
    s.autosave_keep = kMaxAutosaveKeep;
    CHECK(validate(s, why) == SettingsRefusal::None);
    s.autosave_keep = kMaxAutosaveKeep + 1;
    CHECK(validate(s, why) == SettingsRefusal::AutosaveKeep && mentions(why, "autosave copies"));
    CHECK(kLastSettingsRefusal == static_cast<uint32_t>(SettingsRefusal::AutosaveKeep));
}

struct Rig {
    FakeEngine engine;
    Inbox in;
    fs::path dir;
    std::string file;

    Rig() {
        std::string error;
        CHECK(engine.connect(error));
        dir = fs::temp_directory_path() / "sonora-api-autosave-restore";
        fs::remove_all(dir);
        fs::create_directories(dir / "A" / "Audio Files");
        file = (dir / "A" / "A.sonora").string();
    }
    ~Rig() { fs::remove_all(dir); }

    CommandReply reply_to(uint64_t seq) {
        engine.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
    }

    std::string serialized() {
        std::string bytes, error;
        CHECK(sonora::model::serialize(engine.document(), sonora::model::WriteInfo{"test", 1},
                                       bytes, error));
        return bytes;
    }

    CommandReply add_track() {
        const sonora::model::Snapshot& doc = engine.document();
        sonora::model::Id next = doc.next_id;
        sonora::model::AddTrack add;
        add.track = next++;
        add.playlist = next++;
        add.name = "Autosaved";
        add.playlist_name = "Autosaved.01";
        ModelRequest m;
        m.action = ModelAction::Apply;
        std::string error;
        CHECK(sonora::model::encode_operation(add, m.op, error));
        return reply_to(engine.submit(m));
    }

    CommandReply load(const std::string& bytes, bool restore) {
        LoadOptions options;
        options.restore_autosave = restore;
        ModelRequest m;
        m.action = ModelAction::Load;
        m.op = wire::encode_load(file, bytes, options);
        return reply_to(engine.submit(m));
    }

    CommandReply discard() {
        ModelRequest m;
        m.action = ModelAction::DiscardAutosave;
        return reply_to(engine.submit(m));
    }

    std::size_t tracks() const { return engine.document().edit->tracks.size(); }
};

void the_fake_restores_and_reverts() {
    Rig rig;
    rig.engine.poll(rig.in);
    const std::string saved = rig.serialized();
    std::ofstream(rig.file, std::ios::binary) << saved;
    const std::size_t saved_tracks = rig.tracks();
    CHECK(rig.add_track().result == DispatchResult::Ok);
    const std::string autosaved = rig.serialized();
    const std::size_t autosaved_tracks = rig.tracks();
    CHECK(autosaved_tracks == saved_tracks + 1);

    // An old client's Load: the file's bytes, reply 0, though an autosave
    // stands for the file.
    rig.engine.set_autosave(rig.file, autosaved, 1795600000123ull);
    CommandReply r = rig.load(saved, false);
    CHECK(r.result == DispatchResult::Ok && r.restored_from_autosave_at == 0);
    CHECK(rig.tracks() == saved_tracks && rig.engine.saved_file() == rig.file);

    // With the flag: the autosave's document, the file still the session's.
    r = rig.load(saved, true);
    CHECK(r.result == DispatchResult::Ok && r.restored_from_autosave_at == 1795600000123ull);
    CHECK(rig.tracks() == autosaved_tracks && rig.engine.saved_file() == rig.file);

    // Revert to saved: the file's bytes, the autosave set aside.
    r = rig.discard();
    CHECK(r.result == DispatchResult::Ok && r.restored_from_autosave_at == 0);
    CHECK(rig.tracks() == saved_tracks && rig.engine.autosaves_discarded() == 1);
    r = rig.load(saved, true);
    CHECK(r.result == DispatchResult::Ok && r.restored_from_autosave_at == 0);
    CHECK(rig.tracks() == saved_tracks);

    // A new session has no saved file to revert to.
    ModelRequest fresh;
    fresh.action = ModelAction::Load;
    fresh.op = wire::encode_load("", saved);
    CHECK(rig.reply_to(rig.engine.submit(fresh)).result == DispatchResult::Ok);
    r = rig.discard();
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "no saved file"));
}

}  // namespace

int main() {
    a_load_without_the_flag_is_unchanged();
    a_restore_load_round_trips();
    a_restore_names_a_saved_file();
    the_reply_carries_the_autosave_time();
    discard_autosave_round_trips();
    settings_carry_autosave_keep();
    the_fake_restores_and_reverts();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("api_autosave_restore: ok\n");
    return 0;
}

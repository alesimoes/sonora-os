// SPDX-License-Identifier: GPL-3.0-or-later
//
// Restore from autosave (ADR-0303, plan ui.autosave_restore section 7): the
// newer-autosave choice, "Revert to saved" setting the autosave aside, the
// rotated copies, and the owner's scenario on the real server over the fake
// backend: an engine killed with edits only in the autosave, a new one
// restoring them, the saved file never written by any of it.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/autosave_restore.h"
#include "sonora/api/wire.h"
#include "sonora/autosave_rotation.h"
#include "sonora/closed_take.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_restore.h"

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora;

constexpr int kTracks = 2;

fs::path fresh_dir(const char* what) {
    static int n = 0;
    fs::path p = fs::temp_directory_path() /
                 ("sonora_test_restore_" + std::string(what) + "_" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p;
}

std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

bool write(const fs::path& p, const std::string& bytes) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary);
    out << bytes;
    return static_cast<bool>(out);
}

// Bounded by progress checks, not by a sleep the test relies on.
bool wait_for(const std::function<bool()>& pred) {
    for (int i = 0; i < 2000 && !pred(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return pred();
}

std::vector<std::string> names_in(const fs::path& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        out.push_back(it->path().filename().string());
    }
    return out;
}

std::size_t count_rotated(const fs::path& dir, const std::string& stem) {
    std::size_t n = 0;
    for (const std::string& name : names_in(dir)) n += session_files::rotated_backup_name(name, stem) ? 1 : 0;
    return n;
}

SessionConfig config(const fs::path& dir) {
    SessionConfig cfg;
    cfg.dir = dir.string();
    cfg.track_count = kTracks;
    cfg.ring_seconds = 1.0;
    return cfg;
}

model::Snapshot start_document(const fs::path& dir) {
    Session probe(config(dir));
    return engine_document(probe);
}

std::string session_bytes(const model::Snapshot& start, const std::string& name, std::uint64_t generation,
                          const char* by = "test") {
    model::Snapshot s = start;
    s.settings.name = name;
    std::string bytes, error;
    CHECK(model::serialize(s, model::WriteInfo{by, generation}, bytes, error));
    return bytes;
}

model::ReplicationUpdate from_wire(const api::ModelUpdate& m) {
    model::ReplicationUpdate u;
    u.kind = static_cast<model::ReplicationUpdate::Kind>(m.kind);
    u.part_count = m.part_count;
    u.part_bytes = m.part_bytes;
    u.revision = m.revision;
    u.undo_floor = m.undo_floor;
    u.next_id = m.next_id;
    u.bytes = m.bytes;
    u.label = m.label;
    return u;
}

// One engine run: a session, the fake interface at real-time pace and the
// server, with a replica of its document. The folder outlives it, as a
// killed process leaves it.
class Run {
public:
    Run(const fs::path& dir, EngineControlServer::Options opts) : session_(config(dir)), audio_(backend()) {
        std::string error;
        ok_ = session_.create_dirs() && audio_.open({"sonora", kTracks, 2, 48000, ""}, session_, error) &&
              audio_.activate(error);
        session_.disk().start();
        engine_ = std::make_unique<InProcessEngine>(session_, &audio_, std::move(opts));
        ok_ = ok_ && engine_->connect(error);
        if (!ok_) std::fprintf(stderr, "  rig: %s\n", error.c_str());
    }
    ~Run() {
        engine_->shutdown();
        audio_.deactivate();
        session_.stop();
        engine_.reset();
    }
    bool ok() const { return ok_; }
    EngineControlServer& server() { return engine_->server(); }

    const api::CommandReply* answer(uint64_t seq) {
        const api::CommandReply* got = nullptr;
        wait_for([&]() {
            pump();
            for (const auto& r : in_.replies) {
                if (r.seq == seq) got = &r;
            }
            return got != nullptr;
        });
        return got;
    }
    const api::CommandReply* submit(api::ModelAction action, const std::string& op) {
        api::ModelRequest m;
        m.action = action;
        m.op = op;
        return answer(engine_->submit(m));
    }
    const api::CommandReply* load(const fs::path& file, const std::string& bytes, bool restore) {
        api::LoadOptions o;
        o.restore_autosave = restore;
        return submit(api::ModelAction::Load, api::wire::encode_load(file.string(), bytes, o));
    }
    bool rename(const model::Snapshot& start, const std::string& name) {
        model::SessionSettings s = start.settings;
        s.name = name;
        std::string op, e;
        model::encode_operation(model::SetSettings{s}, op, e);
        const api::CommandReply* r = submit(api::ModelAction::Apply, op);
        return r != nullptr && r->result == DispatchResult::Ok;
    }
    // Whether the replica comes to hold `name`: the Load's Snapshot may
    // arrive after the one sent at connect, so the wait is on the name.
    bool shows(const std::string& name) {
        return wait_for([&]() {
            pump();
            return replica_.synced() && replica_.current().settings.name == name;
        });
    }
    const std::vector<api::EngineEvent>& events() {
        pump();
        return in_.events;
    }

private:
    void pump() {
        engine_->poll(in_);
        for (; fed_ < in_.model.size(); ++fed_) {
            std::string why;
            replica_.receive(from_wire(in_.model[fed_]), why);
        }
    }
    static FakeBackend::Config backend() {
        FakeBackend::Config cfg;
        FakeBackend::Device d = FakeBackend::umc1820();
        d.capture = kTracks;
        cfg.devices = {d};
        cfg.mode = FakeBackend::Mode::Thread;
        return cfg;
    }

    Session session_;
    FakeBackend audio_;
    std::unique_ptr<InProcessEngine> engine_;
    api::Inbox in_;
    model::Replica replica_;
    std::size_t fed_ = 0;
    bool ok_ = false;
};

EngineControlServer::Options options(const model::Snapshot& start, uint64_t period_ms, bool final_autosave) {
    EngineControlServer::Options opts;
    opts.autosave_period_ms = period_ms;
    opts.final_autosave = final_autosave;
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    return opts;
}

// --- the choice and the set-aside, on files ---

void only_a_newer_autosave_is_chosen() {
    const fs::path dir = fresh_dir("choice");
    const model::Snapshot start = start_document(dir);
    const fs::path file = dir / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    session_restore::Newer newer;
    CHECK(write(file, session_bytes(start, "Saved", 4)));
    CHECK(!session_restore::newer_autosave(file.string(), newer));   // none
    CHECK(write(autosave, session_bytes(start, "Same", 4)));
    CHECK(!session_restore::newer_autosave(file.string(), newer));   // not newer
    CHECK(write(autosave, session_bytes(start, "Garbage", 9).substr(0, 20)));
    CHECK(!session_restore::newer_autosave(file.string(), newer));   // unreadable
    CHECK(write(autosave, session_bytes(start, "Edits", 5)));
    CHECK(session_restore::newer_autosave(file.string(), newer));
    CHECK(newer.bytes.find("\"Edits\"") != std::string::npos && newer.saved_at_ms != 0);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

// 2026-12-25: a file saved at 19:42 with generation 0 lost to an autosave of
// 19:30. The generation alone no longer decides.
void an_autosave_written_before_the_file_never_wins() {
    const fs::path dir = fresh_dir("outdated");
    const fs::path other = fresh_dir("outdated_song");
    const model::Snapshot start = start_document(dir);
    const fs::path file = other / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const std::string saved = session_bytes(start, "Saved last", 0);
    const std::string stale = session_bytes(start, "Stale", 7);
    CHECK(write(file, saved) && write(autosave, stale));
    fs::last_write_time(autosave, fs::last_write_time(file) - std::chrono::minutes(12));
    session_restore::Newer newer;
    CHECK(!session_restore::newer_autosave(file.string(), newer));
    CHECK(newer.outdated == autosave.string());
    {
        Run b(dir, options(start, 0, false));
        CHECK(b.ok());
        const api::CommandReply* r = b.load(file, saved, true);
        CHECK(r != nullptr && r->result == DispatchResult::Ok && r->restored_from_autosave_at == 0);
        CHECK(b.shows("Saved last"));
        // Said, with where the autosave is; and it is still there.
        CHECK(wait_for([&]() {
            for (const api::EngineEvent& e : b.events()) {
                if (e.kind == api::EventKind::Notice && e.text.find(autosave.string()) != std::string::npos) return true;
            }
            return false;
        }));
    }
    CHECK(read(autosave) == stale && read(file) == saved);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::remove_all(other, ec);
}

void revert_sets_the_autosave_aside_never_deletes_it() {
    const fs::path dir = fresh_dir("aside");
    const model::Snapshot start = start_document(dir);
    const fs::path file = dir / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const std::string edits = session_bytes(start, "Edits", 5);
    CHECK(write(file, session_bytes(start, "Saved", 4)) && write(autosave, edits));
    std::string moved, why;
    CHECK(session_restore::set_aside_autosave(file.string(), 1795600000, moved, why));
    CHECK(!fs::exists(autosave));
    CHECK(session_files::rotated_backup_name(moved, "Song.autosave"));
    CHECK(read(autosave.parent_path() / moved) == edits);
    // Nothing to set aside is no failure.
    CHECK(session_restore::set_aside_autosave(file.string(), 1795600000, moved, why) && moved.empty());
    std::error_code ec;
    fs::remove_all(dir, ec);
}

long long g_now = 1795600000;
long long fake_now() { return g_now; }

// ADR-0303 §4: at most one copy per 5 minutes, only for new bytes, none
// during a take, the newest `keep` kept; the session file and the Save
// backups untouched.
void rotation_keeps_autosave_keep_copies() {
    const fs::path dir = fresh_dir("rotation");
    const model::Snapshot start = start_document(dir);
    const fs::path file = dir / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const fs::path backups = autosave.parent_path();
    const std::string saved = session_bytes(start, "Saved", 4);
    const fs::path save_backup = backups / "Song.20260101-000000.sonora";
    CHECK(write(file, saved) && write(save_backup, saved));
    session_files::SessionFolder folder;
    AutosaveRotation rotation(nullptr, &fake_now);
    rotation.set_keep(2);
    std::string caution;
    const auto autosave_as = [&](const char* name, long long advance, bool take_open) {
        g_now += advance;
        CHECK(write(autosave, session_bytes(start, name, 5)));
        CHECK(rotation.after_autosave(folder, autosave.string(), take_open, caution));
    };
    autosave_as("one", 0, false);
    CHECK(count_rotated(backups, "Song.autosave") == 1);
    autosave_as("two", 100, false);   // too soon
    CHECK(count_rotated(backups, "Song.autosave") == 1);
    autosave_as("two", 300, false);
    CHECK(count_rotated(backups, "Song.autosave") == 2);
    autosave_as("two", 400, false);   // same bytes
    CHECK(count_rotated(backups, "Song.autosave") == 2);
    autosave_as("three", 400, false);
    CHECK(rotation.copies_written() == 3);
    CHECK(count_rotated(backups, "Song.autosave") == 2);
    autosave_as("four", 400, true);   // a take is open
    CHECK(rotation.copies_written() == 3);
    CHECK(read(file) == saved && read(save_backup) == saved);
    CHECK(count_rotated(backups, "Song") == 1);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

// --- the owner's scenario on the real server ---

void a_killed_engine_comes_back_from_its_autosave() {
    const fs::path dir = fresh_dir("kill");
    const fs::path other = fresh_dir("kill_song");
    const model::Snapshot start = start_document(dir);
    const fs::path file = other / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const fs::path backups = autosave.parent_path();
    const std::string saved = session_bytes(start, "Saved", 4);
    CHECK(write(file, saved));
    {
        Run a(dir, options(start, 50, false));
        CHECK(a.ok());
        const api::CommandReply* r = a.load(file, saved, true);
        CHECK(r != nullptr && r->result == DispatchResult::Ok && r->restored_from_autosave_at == 0);
        CHECK(a.rename(start, "Edited, never saved"));
        CHECK(wait_for([&]() { return read(autosave).find("Edited, never saved") != std::string::npos; }));
        // Destroyed with no Save and no final autosave: a kill.
    }
    CHECK(read(file) == saved);
    {
        Run b(dir, options(start, 50, true));
        CHECK(b.ok());
        const api::CommandReply* r = b.load(file, saved, true);
        CHECK(r != nullptr && r->result == DispatchResult::Ok && r->restored_from_autosave_at != 0);
        CHECK(b.shows("Edited, never saved"));
        // The autosave restored from is this run's to replace: no
        // "earlier run" copy, and a successful autosave posts nothing.
        CHECK(b.rename(start, "Edited again"));
        CHECK(wait_for([&]() { return read(autosave).find("Edited again") != std::string::npos; }));
        CHECK(wait_for([&]() { return b.server().autosaves() >= 1; }));
        for (const std::string& name : names_in(backups)) CHECK(name.find("recovered") == std::string::npos);
        for (const api::EngineEvent& e : b.events()) {
            if (e.text.find("utosave") != std::string::npos) std::fprintf(stderr, "  event: %s\n", e.text.c_str());
            CHECK(e.text.find("utosave") == std::string::npos);
        }
        CHECK(count_rotated(backups, "Song.autosave") >= 1);
        CHECK(count_rotated(backups, "Song") == 0);
        CHECK(read(file) == saved);

        // "Revert to saved": the file's document again, the autosave aside.
        r = b.submit(api::ModelAction::DiscardAutosave, std::string());
        CHECK(r != nullptr && r->result == DispatchResult::Ok && r->restored_from_autosave_at == 0);
        CHECK(b.shows("Saved"));
        CHECK(!fs::exists(autosave));
        bool kept = false;
        for (const std::string& name : names_in(backups)) {
            kept = kept || (session_files::rotated_backup_name(name, "Song.autosave") &&
                            read(backups / name).find("Edited again") != std::string::npos);
        }
        CHECK(kept);
        CHECK(read(file) == saved);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::remove_all(other, ec);
}

// Killed during an autosave write: the rename never happened, so the
// previous autosave is what comes back, and the half-written tmp is not.
void a_kill_during_the_autosave_write_restores_the_one_before() {
    const fs::path dir = fresh_dir("kill_write");
    const fs::path other = fresh_dir("kill_write_song");
    const model::Snapshot start = start_document(dir);
    const fs::path file = other / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const std::string saved = session_bytes(start, "Saved", 4);
    const std::string previous = session_bytes(start, "Previous autosave", 5, "sonora-engine");
    CHECK(write(file, saved) && write(autosave, previous));
    CHECK(write(autosave.string() + ".tmp", session_bytes(start, "Half written", 5).substr(0, 40)));
    {
        Run b(dir, options(start, 0, true));
        CHECK(b.ok());
        const api::CommandReply* r = b.load(file, saved, true);
        CHECK(r != nullptr && r->result == DispatchResult::Ok && r->restored_from_autosave_at != 0);
        CHECK(b.shows("Previous autosave"));
        // A Save covers the autosave: the next restore finds it not newer.
        r = b.submit(api::ModelAction::Save, api::wire::encode_save(file.string(), session_bytes(start, "Previous autosave", 6)));
        CHECK(r != nullptr && r->result == DispatchResult::Ok);
        session_restore::Newer newer;
        CHECK(!session_restore::newer_autosave(file.string(), newer));
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::remove_all(other, ec);
}

// Not newer: the file opens, the reply says nothing was restored.
void a_restore_load_with_an_older_autosave_opens_the_file() {
    const fs::path dir = fresh_dir("older");
    const fs::path other = fresh_dir("older_song");
    const model::Snapshot start = start_document(dir);
    const fs::path file = other / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const std::string saved = session_bytes(start, "Saved", 5);
    CHECK(write(file, saved) && write(autosave, session_bytes(start, "Stale", 5)));
    {
        Run b(dir, options(start, 0, true));
        const api::CommandReply* r = b.load(file, saved, true);
        CHECK(r != nullptr && r->result == DispatchResult::Ok && r->restored_from_autosave_at == 0);
        CHECK(b.shows("Saved"));
        // Revert with nothing newer still opens the file.
        r = b.submit(api::ModelAction::DiscardAutosave, std::string());
        CHECK(r != nullptr && r->result == DispatchResult::Ok);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::remove_all(other, ec);
}

// Exit with unsaved edits: the last autosave is written as the server
// stops, so the next launch has them. No periodic autosave fires first.
void a_clean_exit_writes_a_last_autosave() {
    const fs::path dir = fresh_dir("exit");
    const fs::path other = fresh_dir("exit_song");
    const model::Snapshot start = start_document(dir);
    const fs::path file = other / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const std::string saved = session_bytes(start, "Saved", 4);
    CHECK(write(file, saved));
    {
        Run b(dir, options(start, 3600000, true));
        CHECK(b.load(file, saved, false) != nullptr);
        CHECK(b.rename(start, "Unsaved at exit"));
        CHECK(!fs::exists(autosave));
    }
    CHECK(read(autosave).find("Unsaved at exit") != std::string::npos);
    CHECK(read(file) == saved);
    // A DiscardAutosave with no saved file is refused in words.
    {
        Run c(dir, options(start, 0, true));
        const api::CommandReply* r = c.submit(api::ModelAction::DiscardAutosave, std::string());
        CHECK(r != nullptr && r->result == DispatchResult::Failed && !r->message.empty());
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::remove_all(other, ec);
}

}  // namespace

int main() {
    only_a_newer_autosave_is_chosen();
    an_autosave_written_before_the_file_never_wins();
    revert_sets_the_autosave_aside_never_deletes_it();
    rotation_keeps_autosave_keep_copies();
    a_killed_engine_comes_back_from_its_autosave();
    a_kill_during_the_autosave_write_restores_the_one_before();
    a_restore_load_with_an_older_autosave_opens_the_file();
    a_clean_exit_writes_a_last_autosave();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("autosave_restore: all passed\n");
    return 0;
}

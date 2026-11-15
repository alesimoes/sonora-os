// SPDX-License-Identifier: GPL-3.0-or-later
//
// The record folder when it is held but not in use (ADR-0204 amendment of
// 2026-11-15): unusable at start-up, or overridden by --sessions for the
// run. The report says so (kSettingsPendingRecordFolder) so the window does
// not claim takes go there; new sessions go to the sessions folder; a set
// that keeps the folder takes it once it can be used, unless --sessions
// holds, and a set that changes it takes it at once. Only an Untitled
// folder in the record folder may be opened as an unsaved recording.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "sonora/active_folder.h"
#include "sonora/api/engine_settings.h"
#include "sonora/api/wire.h"
#include "sonora/closed_take.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/engine_settings_store.h"
#include "sonora/model/session_file.h"
#include "sonora/session.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora;

constexpr uint32_t kNotInUse = api::kSettingsPendingRecordFolder;

fs::path fresh(const char* what) {
    const fs::path p = fs::absolute(fs::temp_directory_path() /
                                    (std::string("sonora_test_record_folder_fb_") + what));
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p;
}

api::EngineSettings holding(const fs::path& folder) {
    api::EngineSettings s;
    s.record_folder = folder.string();
    return s;
}

int the_store_says_it_is_not_in_use() {
    const fs::path dir = fresh("store");
    const fs::path takes = dir / "Drive" / "Takes";
    EngineSettingsFile store("", holding(takes), holding(takes));
    CHECK(store.report().pending == 0);
    // Start-up found the drive missing: held, not in use.
    store.use_record_folder("", false);
    CHECK(store.report().pending == kNotInUse);
    CHECK(store.report().settings.record_folder == takes.string());

    // A set that keeps it while the drive is still missing is not refused
    // for it, and the folder stays out of use; nothing above it is made.
    api::EngineSettingsSet set;
    set.settings = holding(takes);
    set.settings.backup_count = 4;
    api::EngineSettingsReport r = store.set(set);
    CHECK(r.refusal == api::SettingsRefusal::None && r.pending == kNotInUse);
    CHECK(!fs::exists(dir / "Drive"));

    // Plugged in: the next set that keeps it takes it.
    fs::create_directories(dir / "Drive");
    r = store.set(set);
    CHECK(r.refusal == api::SettingsRefusal::None && r.pending == 0);
    CHECK(store.running().record_folder == takes.string());

    // --sessions holds for the run: keeping the folder does not lift it...
    EngineSettingsFile flagged("", holding(takes), holding(takes));
    flagged.use_record_folder("", true);
    r = flagged.set(set);
    CHECK(r.pending == kNotInUse && flagged.running().record_folder.empty());
    // ...changing it does: the operator chose it now.
    set.settings.record_folder = (dir / "Drive" / "Other").string();
    r = flagged.set(set);
    CHECK(r.refusal == api::SettingsRefusal::None && r.pending == 0);
    CHECK(flagged.running().record_folder == set.settings.record_folder);
    fs::remove_all(dir);
    return 0;
}

bool wait_reply(InProcessEngine& engine, uint64_t seq, api::CommandReply& out) {
    api::Inbox in;
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const auto& r : in.replies) {
            if (r.seq == seq) {
                out = r;
                return true;
            }
        }
        in.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

bool wait_report(InProcessEngine& engine, uint64_t seq, api::EngineSettingsReport& out) {
    api::Inbox in;
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const auto& r : in.settings) {
            if (r.seq == seq) {
                out = r;
                return true;
            }
        }
        in.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

int new_sessions_follow_the_folder_in_use() {
    const fs::path dir = fresh("server");
    const fs::path sessions = dir / "Sessions";
    const fs::path takes = dir / "Drive" / "Takes";
    const fs::path first = sessions / "Open";
    fs::create_directories(first / "Audio Files");

    SessionConfig cfg;
    cfg.dir = first.string();
    cfg.track_count = 1;
    Session session(cfg);
    CHECK(session.create_dirs());
    const model::Snapshot start = engine_document(session);

    // As engine/app starts it when the drive is missing.
    EngineSettingsFile store("", holding(takes), holding(takes));
    store.use_record_folder("", false);
    ActiveFolder folder;
    EngineControlServer::Options opts;
    opts.settings = &store;
    opts.sessions_root = sessions.string();
    opts.active_folder = &folder;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));

    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load("", bytes);
    api::CommandReply reply;
    CHECK(wait_reply(engine, engine.submit(load), reply));
    CHECK(reply.result == DispatchResult::Ok);
    CHECK(fs::path(*session.folder()).parent_path() == sessions);
    CHECK(!fs::exists(dir / "Drive"));

    // Plugged in, and the window sends what it shows: now in use.
    fs::create_directories(dir / "Drive");
    api::EngineSettingsSet set;
    set.settings = holding(takes);
    api::EngineSettingsReport r;
    const uint64_t seq = engine.send_settings(set);
    CHECK(wait_report(engine, seq, r));
    CHECK(r.refusal == api::SettingsRefusal::None && r.pending == 0);
    // Something in the session, so File > New makes another folder.
    std::ofstream(fs::path(*session.folder()) / "Audio Files" / "x.txt") << "x";
    CHECK(wait_reply(engine, engine.submit(load), reply));
    CHECK(reply.result == DispatchResult::Ok);
    CHECK(fs::path(*session.folder()).parent_path() == takes);

    // A folder in the record folder opens as an unsaved recording only when
    // it is one the engine made (Untitled), not any folder that is there.
    fs::create_directories(takes / "Band Photos");
    api::ModelRequest open;
    open.action = api::ModelAction::Load;
    open.op = api::wire::encode_load((takes / "Band Photos").string(), bytes);
    CHECK(wait_reply(engine, engine.submit(open), reply));
    CHECK(reply.result == DispatchResult::Failed);
    CHECK(reply.message.find("not a session folder") != std::string::npos);
    fs::create_directories(takes / "Untitled 7");
    open.op = api::wire::encode_load((takes / "Untitled 7").string(), bytes);
    CHECK(wait_reply(engine, engine.submit(open), reply));
    CHECK(reply.result == DispatchResult::Ok);
    engine.shutdown();
    fs::remove_all(dir);
    return 0;
}

}  // namespace

int main() {
    if (the_store_says_it_is_not_in_use() != 0) return 1;
    if (new_sessions_follow_the_folder_in_use() != 0) return 1;
    std::printf("record folder fallback: ok\n");
    return 0;
}

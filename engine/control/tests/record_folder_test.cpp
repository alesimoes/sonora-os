// SPDX-License-Identifier: GPL-3.0-or-later
//
// The default record folder (ADR-0204 amendment of 2026-11-15, protocol 76):
// the engine checks a new folder on its control thread (made if missing,
// written in) and refuses one it cannot use in words; the value survives a
// restart in the preferences file; start-up falls back to the sessions
// folder, saying so, when the folder is gone; and a new session opened after
// the set is made in the folder and records its takes there, while the
// session that was open keeps its own folder.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include "sonora/active_folder.h"
#include "sonora/api/engine_settings.h"
#include "sonora/api/wire.h"
#include "sonora/closed_take.h"
#include "sonora/command.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/engine_settings_store.h"
#include "sonora/model/session_file.h"
#include "sonora/record_folder.h"
#include "sonora/session.h"
#include "sonora/session_commands.h"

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

fs::path fresh(const char* what) {
    const fs::path p = fs::absolute(fs::temp_directory_path() /
                                    (std::string("sonora_test_record_folder_") + what));
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p;
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

bool touch(const fs::path& p) {
    std::ofstream out(p, std::ios::binary);
    out << "x";
    return static_cast<bool>(out);
}

bool contains(const std::string& s, const std::string& what) {
    return s.find(what) != std::string::npos;
}

int the_folder_is_checked() {
    const fs::path dir = fresh("check");
    std::string why;
    // A missing folder whose parent is there is made, and no probe is left.
    const fs::path deep = dir / "drive" / "Takes";
    // Its missing parents are never made: an unplugged drive's mount point
    // is an ordinary folder that must not take the takes.
    CHECK(!check_record_folder(deep.string(), why));
    CHECK(contains(why, "is not there") && !fs::exists(dir / "drive"));
    fs::create_directories(dir / "drive");
    CHECK(check_record_folder(deep.string() + "/", why));
    CHECK(fs::is_directory(deep) && fs::is_empty(deep));
    std::string made_why;
    CHECK(ActiveFolder::make_untitled((dir / "gone" / "Takes").string(), made_why, false).empty());
    CHECK(!fs::exists(dir / "gone") && contains(made_why, "is not there"));

    CHECK(!check_record_folder("Takes", why));
    CHECK(contains(why, "not an absolute folder"));

    // A file where the folder would go: it cannot be made, and the reason
    // names the folder.
    CHECK(touch(dir / "plain"));
    const fs::path under_file = dir / "plain" / "Takes";
    CHECK(!check_record_folder(under_file.string(), why));
    CHECK(contains(why, under_file.string()) && contains(why, "cannot be made"));
    CHECK(!check_record_folder((dir / "plain").string(), why));

    // Start-up: the folder when it works, else the sessions folder, said.
    std::string notice;
    CHECK(start_session_root("", "/s", notice) == "/s" && notice.empty());
    CHECK(start_session_root(deep.string(), "/s", notice) == deep.string() && notice.empty());
    CHECK(start_session_root(under_file.string(), "/s", notice) == "/s");
    CHECK(contains(notice, under_file.string()) && contains(notice, "made in /s instead"));
    CHECK(new_session_root("", "/s") == "/s" && new_session_root("/r", "/s") == "/r");
    fs::remove_all(dir);
    return 0;
}

int the_store_checks_and_keeps_it() {
    const fs::path dir = fresh("store");
    const std::string file = engine_settings_file((dir / "config").string());
    const fs::path takes = dir / "Takes";
    {
        EngineSettingsFile store(file, api::EngineSettings{}, api::EngineSettings{});
        api::EngineSettingsSet set;
        set.seq = 2;
        set.settings.record_folder = takes.string();
        api::EngineSettingsReport r = store.set(set);
        CHECK(r.refusal == api::SettingsRefusal::None && r.reason.empty());
        CHECK(r.pending == 0);   // the next new session uses it; no restart
        CHECK(fs::is_directory(takes));
        CHECK(contains(slurp(file), "record_folder=" + takes.string() + "\n"));

        // A folder it cannot make: refused whole, named, nothing stored.
        CHECK(touch(dir / "plain"));
        const std::string kept = slurp(file);
        set.seq = 3;
        set.settings.backup_count = 3;
        set.settings.record_folder = (dir / "plain" / "Takes").string();
        r = store.set(set);
        CHECK(r.seq == 3 && r.refusal == api::SettingsRefusal::RecordFolder);
        CHECK(contains(r.reason, (dir / "plain" / "Takes").string()));
        CHECK(r.settings.record_folder == takes.string() && r.settings.backup_count == 20);
        CHECK(slurp(file) == kept);

        // The held folder is not checked again: unplugged since, it does not
        // refuse a change of something else.
        fs::remove_all(takes);
        CHECK(touch(takes));
        set.settings.record_folder = takes.string();
        r = store.set(set);
        CHECK(r.refusal == api::SettingsRefusal::None && store.held().backup_count == 3);
        fs::remove(takes);
    }
    // The next engine reads it back; an empty value is the sessions folder.
    api::EngineSettings got;
    std::string why;
    CHECK(load_engine_settings(file, got, why));
    CHECK(got.record_folder == takes.string() && got.backup_count == 3);

    // A file holding a relative folder is refused at start, naming it.
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "record_folder=Takes\n";
    }
    api::EngineSettings bad;
    CHECK(!load_engine_settings(file, bad, why));
    CHECK(contains(why, "record folder \"Takes\""));
    fs::remove_all(dir);
    return 0;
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

int a_new_session_records_into_the_folder() {
    const fs::path dir = fresh("session");
    const fs::path sessions = dir / "Sessions";
    const fs::path takes = dir / "Drive" / "Takes";
    const fs::path first = sessions / "Open";
    fs::create_directories(first / "Audio Files");
    fs::create_directories(dir / "Drive");   // the drive is plugged in
    CHECK(touch(first / "Audio Files" / "Audio 1_01.wav"));

    SessionConfig cfg;
    cfg.dir = first.string();
    cfg.track_count = 1;
    cfg.ring_seconds = 0.01;
    Session session(cfg);
    CHECK(session.create_dirs());
    const model::Snapshot start = engine_document(session);

    EngineSettingsFile store((dir / "engine-settings.conf").string(), api::EngineSettings{},
                             api::EngineSettings{});
    ActiveFolder folder;   // outlives the server, as engine/app's does
    EngineControlServer::Options opts;
    opts.settings = &store;
    opts.sessions_root = sessions.string();
    opts.active_folder = &folder;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));

    // A folder it cannot use is refused over the wire, in words.
    CHECK(touch(dir / "plain"));
    api::EngineSettingsSet set;
    set.settings.record_folder = (dir / "plain" / "x").string();
    api::EngineSettingsReport r;
    uint64_t seq = engine.send_settings(set);
    CHECK(wait_report(engine, seq, r));
    CHECK(r.refusal == api::SettingsRefusal::RecordFolder && !r.reason.empty());
    CHECK(r.settings.record_folder.empty());

    set.settings.record_folder = takes.string();
    seq = engine.send_settings(set);
    CHECK(wait_report(engine, seq, r));
    CHECK(r.refusal == api::SettingsRefusal::None && r.settings.record_folder == takes.string());
    // The open session keeps its folder and its take.
    CHECK(*session.folder() == first.string());
    CHECK(fs::exists(first / "Audio Files" / "Audio 1_01.wav"));

    // File > New: the new session's folder is made in the record folder.
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load("", bytes);
    api::CommandReply reply;
    CHECK(wait_reply(engine, engine.submit(load), reply));
    CHECK(reply.result == DispatchResult::Ok);
    const fs::path made(*session.folder());
    CHECK(made.parent_path() == takes);
    CHECK(made.filename() == "Untitled");
    CHECK(!fs::exists(sessions / "Untitled"));
    engine.shutdown();

    // Its takes land there; the old session's take was not moved.
    CommandRegistry reg;
    int take = 1;
    bool quit = false;
    install_session_commands(reg, session, take, quit);
    session.disk().start();
    session.tracks()[0]->set_rec_armed(true);
    CHECK(reg.dispatch("transport.record") == DispatchResult::Ok);
    CHECK(reg.dispatch("transport.stop") == DispatchResult::Ok);
    session.stop();
    CHECK(fs::exists(made / "Audio Files" / "Audio 1_01.wav"));
    CHECK(fs::exists(first / "Audio Files" / "Audio 1_01.wav"));
    fs::remove_all(dir);
    return 0;
}

}  // namespace

int main() {
    if (the_folder_is_checked() != 0) return 1;
    if (the_store_checks_and_keeps_it() != 0) return 1;
    if (a_new_session_records_into_the_folder() != 0) return 1;
    std::printf("record folder: ok\n");
    return 0;
}

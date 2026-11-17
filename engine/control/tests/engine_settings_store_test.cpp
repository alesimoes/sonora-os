// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's Preferences values (ADR-0204, protocol 71): kept in a file
// that survives a restart; a file out of range refused at start-up with a
// reason naming the value, never clamped; a set stored whole or refused
// whole; and the control server answering EngineSettingsSet over the wire,
// telling a fresh client what it holds after Hello.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include "sonora/api/engine_settings.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/engine_settings_store.h"
#include "sonora/session.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora;

fs::path fresh(const char* what) {
    const fs::path p =
        fs::temp_directory_path() / (std::string("sonora_test_engine_settings_") + what);
    std::error_code ec;
    fs::remove_all(p, ec);
    return p;
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

api::EngineSettings changed() {
    api::EngineSettings s;
    s.autosave_interval_s = 300;
    s.backup_count = 5;
    s.automatch_ms = 1200;
    s.device_id = "hw:CARD=UMC1820,DEV=0";
    s.buffer_frames = 256;
    return s;
}

int values_survive_restart() {
    const fs::path dir = fresh("restart");
    const std::string file = engine_settings_file(dir.string());
    CHECK(file == (dir / "engine-settings.conf").string());

    // Nothing was ever set: the defaults, and no refusal.
    api::EngineSettings got;
    got.backup_count = 7;
    std::string why;
    CHECK(load_engine_settings(file, got, why));
    CHECK(got.backup_count == 7);

    // One engine stores them through the store a client's set reaches...
    {
        EngineSettingsFile store(file, api::EngineSettings{}, api::EngineSettings{});
        api::EngineSettingsSet set;
        set.seq = 4;
        set.settings = changed();
        const api::EngineSettingsReport r = store.set(set);
        CHECK(r.seq == 4);
        CHECK(r.refusal == api::SettingsRefusal::None && r.reason.empty());
        CHECK(r.settings == changed());
        // The device, the buffer and AutoMatch wait for a restart; the
        // autosave interval and the backup count are applied at once.
        CHECK(r.pending == api::kSettingsPendingRestart);
    }
    // ...and the next one starts with them.
    api::EngineSettings next;
    CHECK(load_engine_settings(file, next, why));
    CHECK(next == changed());
    EngineSettingsFile restarted(file, next, next);
    CHECK(restarted.report().settings == changed());
    CHECK(restarted.report().pending == 0);

    // Only autosave and backups changed: nothing waits.
    api::EngineSettingsSet set;
    set.settings = changed();
    set.settings.autosave_interval_s = 0;
    set.settings.backup_count = 0;
    CHECK(restarted.set(set).pending == 0);
    fs::remove_all(dir);
    return 0;
}

int put_file(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
    return 0;
}

int start_up_refuses_with_a_reason() {
    const fs::path dir = fresh("startup");
    const fs::path file = dir / "engine-settings.conf";
    std::string why;

    put_file(file, "autosave_interval_s=60\nbackup_count=5000\n");
    api::EngineSettings got;
    CHECK(!load_engine_settings(file.string(), got, why));
    // The file, the value and its range: what the operator has to fix.
    CHECK(why.find(file.string()) != std::string::npos);
    CHECK(why.find("backup count 5000") != std::string::npos);
    CHECK(why.find("1000") != std::string::npos);
    // Never clamped, and nothing half-taken.
    CHECK(got == api::EngineSettings{});

    put_file(file, "# comment\nautomatch_ms=2\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    CHECK(why.find("AutoMatch time 2 ms") != std::string::npos);

    put_file(file, "buffer_frames=8\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    CHECK(why.find("buffer of 8 frames") != std::string::npos);

    put_file(file, "backup_count=20\nautosave_interval_s=6O\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    CHECK(why.find("line 2") != std::string::npos);
    CHECK(why.find("autosave_interval_s") != std::string::npos);

    put_file(file, "automatch_ms=-5\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    put_file(file, "buffer_frames=99999999999\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    put_file(file, "just words\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    CHECK(why.find("not key=value") != std::string::npos);
    put_file(file, "device=" + std::string(api::kMaxDeviceIdBytes + 1, 'x') + "\n");
    CHECK(!load_engine_settings(file.string(), got, why));
    CHECK(why.find("audio device id") != std::string::npos);
    CHECK(got == api::EngineSettings{});

    // A newer engine's key is skipped; CRLF line ends are read.
    put_file(file, "future_key=1\r\nbackup_count=3\r\ndevice=USB Audio Pro\r\n");
    CHECK(load_engine_settings(file.string(), got, why));
    CHECK(got.backup_count == 3 && got.device_id == "USB Audio Pro");
    fs::remove_all(dir);
    return 0;
}

int a_set_is_stored_whole_or_refused_whole() {
    const fs::path dir = fresh("whole");
    const fs::path file = dir / "engine-settings.conf";
    EngineSettingsFile store(file.string(), api::EngineSettings{}, api::EngineSettings{});

    api::EngineSettingsSet set;
    set.seq = 9;
    set.settings = changed();
    set.settings.automatch_ms = 9000;   // one bad value among good ones
    const api::EngineSettingsReport r = store.set(set);
    CHECK(r.seq == 9);
    CHECK(r.refusal == api::SettingsRefusal::AutomatchTime);
    CHECK(r.reason.find("9000") != std::string::npos);
    CHECK(r.settings == api::EngineSettings{});
    CHECK(store.held() == api::EngineSettings{});
    CHECK(!fs::exists(file));

    // The file cannot be written (its folder is a file): NotStored, and the
    // values held are the old ones.
    put_file(dir / "blocker", "x");
    EngineSettingsFile stuck((dir / "blocker" / "engine-settings.conf").string(),
                             api::EngineSettings{}, api::EngineSettings{});
    set.settings = changed();
    const api::EngineSettingsReport n = stuck.set(set);
    CHECK(n.refusal == api::SettingsRefusal::NotStored);
    CHECK(!n.reason.empty());
    CHECK(stuck.held() == api::EngineSettings{});

    // An empty path keeps them for the run only.
    EngineSettingsFile memory("", api::EngineSettings{}, api::EngineSettings{});
    CHECK(memory.set(set).refusal == api::SettingsRefusal::None);
    CHECK(memory.held() == changed());
    fs::remove_all(dir);
    return 0;
}

// Polls until a report with `seq` arrives; bounded by polls, not by time.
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

int the_server_answers_over_the_wire() {
    const fs::path dir = fresh("server");
    const fs::path file = dir / "config" / "engine-settings.conf";
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 1;
    Session session(cfg);
    session.create_dirs();

    EngineSettingsFile store(file.string(), api::EngineSettings{}, api::EngineSettings{});
    EngineControlServer::Options opts;
    opts.settings = &store;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));

    // After Hello: what the engine holds, seq 0.
    api::EngineSettingsReport r;
    CHECK(wait_report(engine, 0, r));
    CHECK(r.settings == api::EngineSettings{});
    CHECK(r.refusal == api::SettingsRefusal::None);

    api::EngineSettingsSet set;
    set.settings = changed();
    set.settings.buffer_frames = 12;
    uint64_t seq = engine.send_settings(set);
    CHECK(seq != 0);
    CHECK(wait_report(engine, seq, r));
    CHECK(r.refusal == api::SettingsRefusal::BufferFrames);
    CHECK(r.reason.find("buffer of 12 frames") != std::string::npos);
    CHECK(r.settings == api::EngineSettings{});

    set.settings = changed();
    seq = engine.send_settings(set);
    CHECK(wait_report(engine, seq, r));
    CHECK(r.refusal == api::SettingsRefusal::None);
    CHECK(r.settings == changed());
    CHECK(r.pending == api::kSettingsPendingRestart);
    CHECK(slurp(file).find("device=hw:CARD=UMC1820,DEV=0\n") != std::string::npos);
    engine.shutdown();

    // A server started without a store refuses in words, never silently.
    {
        SessionConfig bare_cfg = cfg;
        bare_cfg.dir = (dir / "bare").string();
        Session bare_session(bare_cfg);
        bare_session.create_dirs();
        EngineControlServer::Options bare;
        InProcessEngine other(bare_session, nullptr, bare);
        CHECK(other.connect(error));
        seq = other.send_settings(set);
        CHECK(wait_report(other, seq, r));
        CHECK(r.refusal == api::SettingsRefusal::NotStored);
        CHECK(!r.reason.empty());
        other.shutdown();
    }
    fs::remove_all(dir);
    return 0;
}

}  // namespace

int main() {
    if (values_survive_restart() != 0) return 1;
    if (start_up_refuses_with_a_reason() != 0) return 1;
    if (a_set_is_stored_whole_or_refused_whole() != 0) return 1;
    if (the_server_answers_over_the_wire() != 0) return 1;
    std::printf("ok\n");
    return 0;
}

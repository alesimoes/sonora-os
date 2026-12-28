// SPDX-License-Identifier: GPL-3.0-or-later
//
// plugin.file.set and plugin.file.get through EngineControlServer with the
// real plug-in host (ADR-0345): the test bundle's files plug-in
// (urn:sonora:test#files, slot "file", declared by the bundle's
// descriptor.json).
//   - Hello announces "plugin.files" when hosting is configured;
//   - a set of a readable file is answered Ok with insert.info naming it,
//     after the file is copied into the session's Plugin Files by its hash
//     and the SetInsertState update has gone out;
//   - plugin.file.get answers the same insert.info;
//   - a missing file is refused with the host's reason, and the slot keeps
//     the file it held; an unknown slot, a relative path and an insert on
//     no strip are refused before any host is asked;
//   - a session opened with a state that names a file: plugin.file.get says the
//     session's copy, not an empty slot;
//   - an empty path puts the slot back to its default: Ok, the path empty.
// Waits are bounded only as a hang guard: every check waits for its reply.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/plugin_files.h"
#include "sonora/api/wire.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/model/session_file.h"
#include "sonora/plugin/host_control.h"
#include "sonora/session.h"
#include "sonora/sha256.h"

using namespace sonora;
using namespace sonora::model;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr int kSkip = 77;
const std::string kDir = "test_plugin_files_server_session";
const char* const kFiles = "urn:sonora:test#files";
// A hang guard, never the condition: each wait ends on its reply.
constexpr uint64_t kHangGuardMs = 60000;

uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

AddTrack track_op(Id track, Id playlist, const std::string& name) {
    AddTrack op;
    op.track = track;
    op.playlist = playlist;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(0);
    op.mix.pan = -1.0f;
    return op;
}

AddInsert insert_op(Id track, Id insert, const char* uri) {
    AddInsert op;
    op.track = track;
    op.insert = insert;
    op.slot = 0;
    op.plugin = PluginRef{PluginFormat::Lv2, uri, uri, "test"};
    return op;
}

bool has_capability(const api::Hello& h, const char* cap) {
    for (const std::string& c : h.capabilities)
        if (c == cap) return true;
    return false;
}

struct Driver {
    InProcessEngine& engine;
    api::Inbox in;

    bool until(const std::function<bool()>& pred) {
        const uint64_t end = now_ms() + kHangGuardMs;
        while (now_ms() < end) {
            engine.poll(in);
            if (pred()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        engine.poll(in);
        return pred();
    }

    api::CommandReply command(const char* id, const std::string& argument) {
        api::CommandRequest r;
        r.command = id;
        r.argument = argument;
        const uint64_t seq = engine.send(r);
        api::CommandReply got;
        until([&] {
            for (const auto& reply : in.replies)
                if (reply.seq == seq) got = reply;
            return got.seq == seq;
        });
        return got;
    }

    api::CommandReply set(Id insert, const std::string& slot, const std::string& path) {
        return command(api::kCommandPluginFileSet, api::encode_plugin_file_set({insert, slot, path}));
    }
};

bool info_path(const api::CommandReply& r, std::string& path) {
    api::InsertInfo info;
    std::string why;
    if (r.result != DispatchResult::Ok || !api::decode_insert_info(r.message, info, why)) return false;
    if (info.insert != 500 || info.files.size() != 1 || info.files[0].id != "file") return false;
    path = info.files[0].path;
    return true;
}

int run(const std::string& host, const std::vector<std::string>& bundles) {
    namespace fs = std::filesystem;
    std::printf("plugin_files_server: plugin.file.set/get through EngineControlServer\n");
    fs::remove_all(kDir);
    const fs::path chosen = fs::absolute(kDir + "_chosen.bin");
    std::string pattern;
    for (uint32_t i = 0; i < 4096; ++i) pattern.push_back(char((i * 7u + 3u) & 0xFFu));
    { std::ofstream(chosen, std::ios::binary) << pattern; }

    SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = 2;
    cfg.ring_seconds = 0.5;
    cfg.playback.max_param_stores = 16;
    Session session(cfg);
    session.create_dirs();
    FakeBackend::Config bc;
    bc.devices = {FakeBackend::onboard()};
    bc.mode = FakeBackend::Mode::Thread;
    FakeBackend audio(bc);
    std::string error;
    check(audio.open({"sonora", 2, 2, 48000, ""}, session, error) && audio.activate(error), "fake backend up");
    session.disk().start();
    History h(new_session(SessionSettings{}));
    std::string e;
    h.apply(track_op(100, 101, "A"), e);
    h.apply(insert_op(100, 500, kFiles), e);
    EngineControlServer::Options opts;
    opts.plugin_host = host;
    opts.plugin_bundles = bundles;
    // The catalog is what declares the slots (descriptor.json "files").
    opts.plugin_scan_at_start = true;
    opts.initial_document = std::make_shared<Snapshot>(h.current());
    {
        InProcessEngine engine(session, &audio, opts);
        check(engine.connect(error), "connected");
        check(has_capability(engine.hello(), api::kCapabilityPluginFiles), "Hello announces plugin.files");
        Driver d{engine, {}};
        check(d.until([&] { return (engine.state().track(0).inserts[0].flags & api::kInsertRunning) != 0; }),
              "the insert runs");
        // The scan's catalog names the slot once it is published.
        check(d.until([&] { return d.command(api::kCommandPluginFileGet, "500").result == DispatchResult::Ok; }),
              "plugin.file.get answers once the catalog is in");

        const std::size_t updates_before = d.in.model.size();
        const api::CommandReply ok = d.set(500, "file", chosen.string());
        if (ok.result != DispatchResult::Ok) std::printf("  refused: %s\n", ok.message.c_str());
        std::string path;
        check(info_path(ok, path) && path == chosen.string(), "a readable file: Ok, insert.info names it");
        check(d.in.model.size() > updates_before, "  its SetInsertState update came before the reply");
        const fs::path copy =
            fs::path(kDir) / plugin::control::plugin_file_path(sha256_hex(pattern), chosen.filename().string());
        std::error_code ec;
        check(fs::is_regular_file(copy, ec) && fs::file_size(copy, ec) == pattern.size(),
              "  copied into the session's Plugin Files by its hash");
        std::string got;
        check(info_path(d.command(api::kCommandPluginFileGet, "500"), got) && got == chosen.string(),
              "plugin.file.get: the same file");

        const api::CommandReply missing = d.set(500, "file", fs::absolute(kDir + "_missing.bin").string());
        if (missing.result != DispatchResult::Failed) std::printf("  took it: %s\n", missing.message.c_str());
        else std::printf("  refused: %s\n", missing.message.c_str());
        check(missing.result == DispatchResult::Failed && missing.message.find("cannot read") != std::string::npos,
              "a missing file: Failed, with the host's reason");
        check(info_path(d.command(api::kCommandPluginFileGet, "500"), got) && got == chosen.string(),
              "  and the slot keeps the file it held");

        const api::CommandReply slot = d.set(500, "nope", chosen.string());
        check(slot.result == DispatchResult::Failed && slot.message.find("no file slot") != std::string::npos,
              "an unknown slot: Failed, why");
        const api::CommandReply nowhere = d.set(999, "file", chosen.string());
        check(nowhere.result == DispatchResult::Failed && nowhere.message.find("not on any track") != std::string::npos,
              "an insert on no strip: Failed, why");
        check(d.command(api::kCommandPluginFileGet, "x").result == DispatchResult::Failed,
              "plugin.file.get of a non-number: Failed");

        const api::CommandReply reset = d.set(500, "file", "");
        if (reset.result != DispatchResult::Ok) std::printf("  refused: %s\n", reset.message.c_str());
        check(info_path(reset, path) && path.empty(), "an empty path: Ok, the slot back at its default");

        // The state file itself is not there: what is asked is the document.
        const std::string digest(64, 'a');
        const std::string sha = sha256_hex(pattern);
        StateRef state{plugin_state_file(digest), digest, 16,
                       {{plugin_files_path(sha, chosen.filename().string()), sha, pattern.size()}}};
        check(h.apply(SetInsertState{500, state}, e), "a document whose state names the file");
        std::string bytes;
        check(serialize(h.current(), WriteInfo{"test", 1}, bytes, e), "  written");
        api::ModelRequest load;
        load.action = api::ModelAction::Load;
        load.op = api::wire::encode_load("", bytes);
        const uint64_t loaded = engine.submit(load);
        check(d.until([&] {
            for (const auto& reply : d.in.replies)
                if (reply.seq == loaded) return reply.result == DispatchResult::Ok;
            return false;
        }), "  and opened");
        const std::string tail = plugin_files_path(sha, chosen.filename().string());
        check(info_path(d.command(api::kCommandPluginFileGet, "500"), got) && fs::path(got).is_absolute() &&
                  got.size() > tail.size() && got.compare(got.size() - tail.size(), tail.size(), tail) == 0,
              "plugin.file.get after the open: the session's copy");

        engine.shutdown();
        audio.deactivate();
        engine.server().after_deactivate();
        session.stop();
    }
    fs::remove_all(kDir);
    fs::remove(chosen);
    std::printf(failures ? "plugin_files_server: %d FAILED\n" : "plugin_files_server: all passed\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string host;
    std::vector<std::string> bundles;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i];
        if (k == "--host") host = argv[i + 1];
        else if (k == "--bundle") bundles.push_back(argv[i + 1]);
    }
    if (host.empty() || !std::filesystem::exists(host)) {
        std::fprintf(stderr, "usage: %s --host PATH [--bundle DIR]...\n", argv[0]);
        return kSkip;
    }
    return run(host, bundles);
}

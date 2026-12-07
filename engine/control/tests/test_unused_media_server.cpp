// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove Unused Audio through the whole control server (ADR-0358): Hello
// announces session.unused_media and the six commands; a file no reader
// names goes scan -> remove -> list -> restore (byte-equal) -> scan ->
// remove -> purge, each reply in the contract's encoding.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/unused_media.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/session.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using namespace sonora;

// Polls until the reply to `seq` is in; bounded by polls, not by time.
const api::CommandReply* await(InProcessEngine& engine, api::Inbox& in, uint64_t seq) {
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const api::CommandReply& r : in.replies) {
            if (r.seq == seq) return &r;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return nullptr;
}

struct Answer {
    bool got = false;
    DispatchResult result = DispatchResult::Failed;
    std::string message;
};

Answer run(InProcessEngine& engine, const char* command, const std::string& argument) {
    api::CommandRequest r;
    r.command = command;
    r.argument = argument;
    api::Inbox in;
    Answer a;
    if (const api::CommandReply* reply = await(engine, in, engine.send(r))) {
        a.got = true;
        a.result = reply->result;
        a.message = reply->message;
        if (a.result != DispatchResult::Ok) std::fprintf(stderr, "  %s: %s\n", command, a.message.c_str());
    }
    return a;
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// Scans and removes every listed file; the batch made, or empty.
std::string scan_and_remove(InProcessEngine& engine, uint64_t expect_bytes) {
    // A save or autosave in flight (one follows the connect) answers busy:
    // the operator scans again, and so does this, bounded by tries.
    Answer s;
    api::UnusedMediaPage page;
    std::string why;
    for (int i = 0; i < 2000; ++i) {
        s = run(engine, api::kCommandScanUnusedMedia, "");
        CHECK(s.got && s.result == DispatchResult::Ok);
        CHECK(api::decode_unused_media_page(s.message, page, why));
        if (page.refusal != api::UnusedMediaRefusal::Busy) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (page.count != 1) std::fprintf(stderr, "  scan: %s\n", s.message.c_str());
    CHECK(page.refusal == api::UnusedMediaRefusal::None && page.count == 1);
    CHECK(page.entries.size() == 1 && page.entries[0].path == "Audio Files/lost.wav" &&
          page.entries[0].bytes == expect_bytes);
    api::UnusedMediaRemove m;
    m.token = page.token;
    m.ranges = {{0, 1}};
    const Answer r = run(engine, api::kCommandRemoveUnusedMedia, api::encode_unused_media_remove(m));
    CHECK(r.got && r.result == DispatchResult::Ok);
    api::UnusedMediaRemoved removed;
    CHECK(api::decode_unused_media_removed(r.message, removed, why));
    CHECK(removed.files == 1 && removed.bytes == expect_bytes);
    // Spent: the token answers stale, as an encoded refusal.
    const Answer again = run(engine, api::kCommandRemoveUnusedMedia, api::encode_unused_media_remove(m));
    api::UnusedMediaRefusalInfo info;
    CHECK(again.result == DispatchResult::Failed &&
          api::decode_unused_media_refusal(again.message, info, why) &&
          info.reason == api::UnusedMediaRefusal::StaleToken);
    return removed.batch;
}

void whole_path() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_unused_media_server";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    fs::create_directories(cfg.dir);
    Session session(cfg);
    CHECK(session.create_dirs());
    const fs::path lost = fs::path(cfg.dir) / "Audio Files" / "lost.wav";
    const std::string bytes(5000, 'L');
    std::ofstream(lost, std::ios::binary) << bytes;
    CHECK(fs::file_size(lost, ec) == bytes.size());

    InProcessEngine engine(session, nullptr, EngineControlServer::Options{});
    std::string error;
    CHECK(engine.connect(error));
    const std::vector<std::string>& caps = engine.hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityUnusedMedia) != caps.end());
    const std::vector<std::string>& impl = engine.hello().implemented_commands;
    for (const char* id : {api::kCommandScanUnusedMedia, api::kCommandUnusedMediaPage,
                           api::kCommandRemoveUnusedMedia, api::kCommandListSessionTrash,
                           api::kCommandRestoreTrash, api::kCommandPurgeTrash}) {
        CHECK(std::find(impl.begin(), impl.end(), id) != impl.end());
    }

    const std::string batch = scan_and_remove(engine, bytes.size());
    CHECK(!fs::exists(lost));

    std::string why;
    api::TrashList list;
    const Answer l = run(engine, api::kCommandListSessionTrash, "");
    CHECK(l.result == DispatchResult::Ok && api::decode_trash_list(l.message, list, why));
    CHECK(list.batches.size() == 1 && list.batches[0].name == batch && list.batches[0].files == 1);

    // Restore takes the bare name and answers the list after.
    const Answer back = run(engine, api::kCommandRestoreTrash, batch);
    CHECK(back.result == DispatchResult::Ok && api::decode_trash_list(back.message, list, why));
    CHECK(list.batches.empty() && read(lost) == bytes);

    const std::string second = scan_and_remove(engine, bytes.size());
    api::TrashPurge purge;
    purge.batches = {second};
    const Answer gone = run(engine, api::kCommandPurgeTrash, api::encode_trash_purge(purge));
    CHECK(gone.result == DispatchResult::Ok && api::decode_trash_list(gone.message, list, why));
    CHECK(list.batches.empty() && !fs::exists(lost));
    CHECK(!fs::exists(fs::path(cfg.dir) / "Trash" / second));

    engine.shutdown();
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    whole_path();
    if (failures == 0) std::printf("unused_media_server: ok\n");
    return failures == 0 ? 0 : 1;
}

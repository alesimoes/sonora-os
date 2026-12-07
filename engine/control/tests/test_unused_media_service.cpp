// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0358 end to end over a session folder on disk: the six commands as
// the server answers them. Files any reader names are never listed (the
// pool, an undone take's source, an autosave, a second session file, the
// orphan offer); one truly unused file is listed, moved, restored
// byte-equal and purged. A corrupt autosave refuses the scan by name; a
// take in flight or a pending save refuses; a token is stale after an
// edit, a new session, a changed file or a session file that names the
// file since, and is spent by one remove.
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/session_files/session_import_copy.h"
#include "sonora/session_files/session_writers.h"
#include "sonora/unused_media_service.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using namespace sonora;
using api::UnusedMediaRefusal;

namespace {

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

model::Snapshot with_sources(const std::vector<std::string>& paths) {
    model::SessionSettings settings;
    settings.name = "Song";
    settings.session_id = model::new_session_id();
    model::Document doc(model::new_session(settings));
    for (const std::string& p : paths) {
        model::AddSource add;
        add.source.id = doc.current().next_id;
        add.source.path = p;
        add.source.channels = 1;
        add.source.length = 480;
        model::ReplicationUpdate u;
        std::string why;
        if (!doc.apply(model::Operation{add}, u, why)) std::fprintf(stderr, "  add: %s\n", why.c_str());
    }
    return doc.current();
}

bool save(const fs::path& p, const model::Snapshot& s) {
    std::string bytes, why;
    model::WriteInfo info;
    info.written_by = "test";
    if (!model::serialize(s, info, bytes, why)) {
        std::fprintf(stderr, "  serialize: %s\n", why.c_str());
        return false;
    }
    write(p, bytes);
    return true;
}

struct Rig {
    fs::path dir;
    std::unique_ptr<model::Document> doc;
    uint64_t generation = 1;
    bool recording = false;
    bool busy = false;
    std::vector<std::string> orphans;
    std::unique_ptr<UnusedMediaService> service;

    explicit Rig(const char* name) {
        dir = fs::temp_directory_path() / name;
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "Audio Files");
        doc = std::make_unique<model::Document>(with_sources({"Audio Files/pool.wav"}));
        UnusedMediaDeps d;
        d.folder = [this]() { return dir.string(); };
        d.document = [this]() { return doc->current(); };
        d.generation = [this]() { return generation; };
        d.recording = [this]() { return recording; };
        d.busy = [this]() { return busy; };
        d.pending_paths = [this]() { return orphans; };
        service = std::make_unique<UnusedMediaService>(std::move(d));
    }
    ~Rig() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    bool run(const char* command, const std::string& argument, std::string& text) {
        bool ok = false;
        CHECK(service->handle(command, argument, ok, text));
        return ok;
    }

    api::UnusedMediaPage scan() {
        std::string text, why;
        api::UnusedMediaPage page;
        CHECK(run(api::kCommandScanUnusedMedia, "", text));
        CHECK(api::decode_unused_media_page(text, page, why));
        return page;
    }

    api::UnusedMediaRefusalInfo refusal(const std::string& text) {
        api::UnusedMediaRefusalInfo r;
        std::string why;
        CHECK(api::decode_unused_media_refusal(text, r, why));
        return r;
    }

    // Removes entries [first, last) of the report under `token`.
    bool remove(uint64_t token, uint64_t first, uint64_t last, std::string& text) {
        api::UnusedMediaRemove m;
        m.token = token;
        m.ranges.push_back({first, last});
        return run(api::kCommandRemoveUnusedMedia, api::encode_unused_media_remove(m), text);
    }

    // An undoable edit: the document revision moves.
    void edit() {
        model::AddTrack t;
        t.track = doc->current().next_id;
        t.playlist = t.track + 1;
        t.name = "Edit";
        t.playlist_name = "Edit";
        t.kind = model::TrackKind::Midi;
        t.channels = 0;
        model::ReplicationUpdate u;
        std::string why;
        if (!doc->apply(model::Operation{t}, u, why)) std::fprintf(stderr, "  edit: %s\n", why.c_str());
    }
};

std::vector<std::string> paths(const api::UnusedMediaPage& p) {
    std::vector<std::string> out;
    for (const auto& e : p.entries) out.push_back(e.path);
    return out;
}

// Every reader keeps its file; only the truly unused one is listed, and it
// goes to the trash, comes back byte-equal, and is purged.
void test_lifecycle() {
    Rig rig("sonora_unused_media_lifecycle");
    for (const char* f : {"pool.wav", "auto.wav", "other.wav", "orphan.wav", "left.wav"}) {
        write(rig.dir / "Audio Files" / f, f);
    }
    const std::string take(100000, 't');
    write(rig.dir / "Audio Files" / "unused.wav", take);
    rig.orphans = {"Audio Files/orphan.wav"};
    CHECK(save(rig.dir / "Song.sonora", rig.doc->current()));
    CHECK(save(rig.dir / "Session File Backups" / "Song.autosave.sonora",
               with_sources({"Audio Files/pool.wav", "Audio Files/auto.wav"})));
    CHECK(save(rig.dir / "Other Mix.sonora", with_sources({"Audio Files/other.wav"})));
    model::SetSettings left{rig.doc->current().settings};
    left.settings.left_takes = {"Audio Files/left.wav"};
    model::ReplicationUpdate u;
    std::string why;
    CHECK(rig.doc->apply(model::Operation{left}, u, why));

    api::UnusedMediaPage page = rig.scan();
    CHECK(page.refusal == UnusedMediaRefusal::None && page.token != 0);
    CHECK(paths(page) == std::vector<std::string>{"Audio Files/unused.wav"});
    CHECK(page.count == 1 && page.total_bytes == take.size());

    std::string text;
    CHECK(rig.remove(page.token, 0, 1, text));
    api::UnusedMediaRemoved removed;
    CHECK(api::decode_unused_media_removed(text, removed, why));
    CHECK(removed.files == 1 && removed.bytes == take.size());
    CHECK(!fs::exists(rig.dir / "Audio Files" / "unused.wav"));
    for (const char* f : {"pool.wav", "auto.wav", "other.wav", "orphan.wav", "left.wav"}) {
        CHECK(read(rig.dir / "Audio Files" / f) == f);
    }
    // Spent: the same token again is stale.
    CHECK(!rig.remove(page.token, 0, 1, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::StaleToken);

    api::TrashList list;
    CHECK(rig.run(api::kCommandListSessionTrash, "", text));
    CHECK(api::decode_trash_list(text, list, why) && list.batches.size() == 1);
    CHECK(list.batches[0].name == removed.batch);

    CHECK(rig.run(api::kCommandRestoreTrash, removed.batch, text));
    CHECK(api::decode_trash_list(text, list, why) && list.batches.empty());
    CHECK(read(rig.dir / "Audio Files" / "unused.wav") == take);

    page = rig.scan();
    CHECK(rig.remove(page.token, 0, 1, text));
    CHECK(api::decode_unused_media_removed(text, removed, why));
    api::TrashPurge purge;
    purge.batches = {removed.batch};
    CHECK(rig.run(api::kCommandPurgeTrash, api::encode_trash_purge(purge), text));
    CHECK(!fs::exists(rig.dir / "Trash" / removed.batch));
    CHECK(!fs::exists(rig.dir / "Audio Files" / "unused.wav"));
    CHECK(read(rig.dir / "Audio Files" / "pool.wav") == "pool.wav");
}

// An undone recording keeps its source in the pool (append-only), so its
// file is never listed.
void test_undone_take_is_kept() {
    Rig rig("sonora_unused_media_undone");
    write(rig.dir / "Audio Files" / "undone.wav", "u");
    model::AddSource add;
    add.source.id = rig.doc->current().next_id;
    add.source.path = "Audio Files/undone.wav";
    add.source.channels = 1;
    add.source.length = 480;
    model::ReplicationUpdate u;
    std::string why;
    CHECK(rig.doc->apply(model::Operation{add}, u, why));
    rig.edit();
    CHECK(rig.doc->undo(u, why));
    CHECK(rig.scan().entries.empty());
}

void test_refusals() {
    Rig rig("sonora_unused_media_refusals");
    write(rig.dir / "Audio Files" / "x.wav", "x");
    rig.recording = true;
    CHECK(rig.scan().refusal == UnusedMediaRefusal::Recording);
    rig.recording = false;
    rig.busy = true;
    CHECK(rig.scan().refusal == UnusedMediaRefusal::Busy);
    rig.busy = false;

    api::UnusedMediaPage page = rig.scan();
    CHECK(page.count == 1);
    std::string text;
    rig.recording = true;
    CHECK(!rig.remove(page.token, 0, 1, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::Recording);
    CHECK(!rig.run(api::kCommandRestoreTrash, "2026-12-07-1630", text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::Recording);
    rig.recording = false;
    CHECK(fs::exists(rig.dir / "Audio Files" / "x.wav"));

    // Past the count.
    CHECK(!rig.remove(page.token, 0, 2, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::BadArgument);

    // A corrupt autosave: refused by name, nothing listed.
    write(rig.dir / "Session File Backups" / "Song.autosave.sonora", "{ not a session");
    page = rig.scan();
    CHECK(page.refusal == UnusedMediaRefusal::UnparsableSession);
    CHECK(page.refused_file == "Session File Backups/Song.autosave.sonora");
    CHECK(page.entries.empty() && page.token == 0);
    // Under Trash/ a session file is not read.
    fs::create_directories(rig.dir / "Trash");
    fs::rename(rig.dir / "Session File Backups" / "Song.autosave.sonora",
               rig.dir / "Trash" / "old.sonora");
    CHECK(rig.scan().refusal == UnusedMediaRefusal::None);
}

void test_stale_tokens() {
    Rig rig("sonora_unused_media_stale");
    write(rig.dir / "Audio Files" / "x.wav", "x");
    std::string text;

    // An edit since the scan.
    api::UnusedMediaPage page = rig.scan();
    rig.edit();
    CHECK(!rig.remove(page.token, 0, 1, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::StaleToken);

    // Another session opened since the scan.
    page = rig.scan();
    ++rig.generation;
    api::UnusedMediaPageRequest q;
    q.token = page.token;
    CHECK(!rig.run(api::kCommandUnusedMediaPage, api::encode_unused_media_page_request(q), text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::StaleToken);
    CHECK(!rig.remove(page.token, 0, 1, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::StaleToken);

    // The listed file changed.
    page = rig.scan();
    write(rig.dir / "Audio Files" / "x.wav", "changed");
    CHECK(!rig.remove(page.token, 0, 1, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::StaleToken);

    // A session file written since names it: scanned again, it is kept.
    page = rig.scan();
    CHECK(page.count == 1);
    CHECK(save(rig.dir / "Kept.sonora", with_sources({"Audio Files/x.wav"})));
    CHECK(!rig.remove(page.token, 0, 1, text));
    CHECK(rig.refusal(text).reason == UnusedMediaRefusal::StaleToken);
    CHECK(fs::exists(rig.dir / "Audio Files" / "x.wav"));
}

// The review's copy race: Import Session Data copies its files one by one
// from the interface's process and names them only after the last. The
// copier is stopped between its two files, and again after both but before
// its sources are applied: neither a scan nor a remove may see the copies.
void test_outside_writer_refuses() {
    Rig rig("sonora_unused_media_writer");
    const fs::path from = rig.dir.parent_path() / "sonora_unused_media_writer_source";
    std::error_code ec;
    fs::remove_all(from, ec);
    write(from / "Audio Files" / "a.wav", "first");
    write(from / "Audio Files" / "b.wav", "second");
    write(rig.dir / "Audio Files" / "old.wav", "old");
    api::UnusedMediaPage before = rig.scan();
    CHECK(before.count == 1 && before.token != 0);

    session_files::ImportPlan plan;
    for (const char* f : {"a.wav", "b.wav"}) {
        session_files::FileCopy c;
        c.source_path = (from / "Audio Files" / f).string();
        c.dest_path = std::string("Audio Files/") + f;
        plan.copies.push_back(c);
    }
    session_files::SessionWriterMark mark;
    std::string why;
    CHECK(mark.begin(rig.dir.string(), why));
    std::atomic<bool> cancel{false};
    bool stopped = false;
    std::string text;
    session_files::CopyReport report;
    session_files::CopyOptions copy_only;
    copy_only.hard_links = false;
    const auto between = [&](const session_files::CopyProgress& p) {
        if (stopped || p.files_done != 1) return;
        if (!fs::exists(rig.dir / "Audio Files" / "a.wav") || fs::exists(rig.dir / "Audio Files" / "b.wav")) {
            return;
        }
        stopped = true;
        CHECK(rig.scan().refusal == UnusedMediaRefusal::Busy);
        CHECK(!rig.remove(before.token, 0, 1, text));
        CHECK(rig.refusal(text).reason == UnusedMediaRefusal::Busy);
    };
    CHECK(session_files::perform_copies(plan, rig.dir.string(), cancel, between, report, copy_only) ==
          session_files::CopyOutcome::Done);
    CHECK(stopped);
    // Both in place, not yet named.
    CHECK(rig.scan().refusal == UnusedMediaRefusal::Busy);
    CHECK(fs::exists(rig.dir / "Audio Files" / "old.wav"));

    rig.doc = std::make_unique<model::Document>(
        with_sources({"Audio Files/pool.wav", "Audio Files/a.wav", "Audio Files/b.wav"}));
    mark.end();
    const api::UnusedMediaPage after = rig.scan();
    CHECK(after.refusal == UnusedMediaRefusal::None);
    CHECK(paths(after) == std::vector<std::string>{"Audio Files/old.wav"});

    // While the engine holds the gate, a writer is refused rather than racing it.
    session_files::SessionWritersGate gate;
    CHECK(gate.acquire(rig.dir.string()));
    session_files::SessionWriterMark late;
    CHECK(!late.begin(rig.dir.string(), why) && !why.empty());
    fs::remove_all(from, ec);
}

}  // namespace

int main() {
    test_lifecycle();
    test_undone_take_is_kept();
    test_refusals();
    test_stale_tokens();
    test_outside_writer_refuses();
    if (failures == 0) std::printf("unused_media_service: ok\n");
    return failures == 0 ? 0 : 1;
}

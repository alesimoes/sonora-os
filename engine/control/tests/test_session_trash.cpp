// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0358 §4: unused files move into Trash/<batch>/ by rename, keep their
// relative path, come back byte-equal on restore, and only a purge unlinks.
// Confined: nothing outside Audio Files/ and Rendered/, nothing through a
// symlink. A batch name is never issued twice, so a purge confirmed against
// an older list cannot unlink a newer batch of the same name.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "sonora/session_trash.h"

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

api::UnusedMediaEntry entry(const std::string& path, uint64_t bytes) {
    api::UnusedMediaEntry e;
    e.path = path;
    e.bytes = bytes;
    return e;
}

// A clock that stays in one minute, so every batch competes for one name.
SessionTrash::Clock fixed_clock(uint64_t* ms) {
    SessionTrash::Clock c;
    c.now_ms = [ms]() { return (*ms)++; };
    c.stamp = [](uint64_t) { return std::string("2026-12-07-1630"); };
    return c;
}

fs::path fresh(const char* name) {
    const fs::path root = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "Audio Files");
    return root;
}

void test_batch_names() {
    CHECK(is_session_trash_batch("2026-12-07-1630"));
    CHECK(is_session_trash_batch("2026-12-07-1630-2"));
    CHECK(is_session_trash_batch("2026-12-07-1630-17"));
    CHECK(!is_session_trash_batch("2026-12-07-1630-1"));
    CHECK(!is_session_trash_batch("2026-12-07-1630-02"));
    CHECK(!is_session_trash_batch("2026-12-07-163"));
    CHECK(!is_session_trash_batch("2026-12-07-1630x"));
    CHECK(!is_session_trash_batch("../2026-12-07-16"));
    CHECK(!is_session_trash_batch("abc"));
}

void test_move_restore_purge() {
    const fs::path s = fresh("sonora_trash_cycle");
    const std::string take(70000, 'x');
    write(s / "Audio Files" / "Take_01.wav", take);
    write(s / "Audio Files" / "sub" / "imp.wav", "imp");
    uint64_t ms = 1000;
    SessionTrash trash(fixed_clock(&ms));
    api::UnusedMediaRemoved out;
    const auto r = trash.move(s.string(),
                              {entry("Audio Files/Take_01.wav", take.size()), entry("Audio Files/sub/imp.wav", 3)},
                              out);
    CHECK(r.reason == UnusedMediaRefusal::None);
    CHECK(out.batch == "2026-12-07-1630" && out.files == 2 && out.bytes == take.size() + 3);
    CHECK(!fs::exists(s / "Audio Files" / "Take_01.wav"));
    CHECK(read(s / "Trash" / out.batch / "Audio Files" / "Take_01.wav") == take);
    CHECK(fs::exists(s / "Trash" / out.batch / "manifest.json"));

    api::TrashList l;
    std::string why;
    CHECK(trash.list(s.string(), l, why));
    CHECK(l.batches.size() == 1 && l.batches[0].name == out.batch && l.batches[0].files == 2 &&
          l.batches[0].created_ms == 1000);

    CHECK(trash.restore(s.string(), out.batch).reason == UnusedMediaRefusal::None);
    CHECK(read(s / "Audio Files" / "Take_01.wav") == take);
    CHECK(read(s / "Audio Files" / "sub" / "imp.wav") == "imp");
    CHECK(!fs::exists(s / "Trash" / out.batch));
    CHECK(trash.list(s.string(), l, why) && l.batches.empty());

    api::UnusedMediaRemoved again;
    CHECK(trash.move(s.string(), {entry("Audio Files/Take_01.wav", take.size())}, again).reason ==
          UnusedMediaRefusal::None);
    // The restored batch's name is not issued again.
    CHECK(again.batch == "2026-12-07-1630-2");
    CHECK(trash.purge(s.string(), {again.batch}).reason == UnusedMediaRefusal::None);
    CHECK(!fs::exists(s / "Trash" / again.batch));
    CHECK(!fs::exists(s / "Audio Files" / "Take_01.wav"));
    CHECK(fs::exists(s / "Audio Files" / "sub" / "imp.wav"));
    fs::remove_all(s);
}

// The review's stale purge: the list named batch X; X was purged; a new
// remove must not be X, so purging X again finds nothing and unlinks nothing.
void test_stale_purge_spares_a_newer_batch() {
    const fs::path s = fresh("sonora_trash_stale");
    write(s / "Audio Files" / "a.wav", "a");
    write(s / "Audio Files" / "b.wav", "b");
    uint64_t ms = 1;
    SessionTrash trash(fixed_clock(&ms));
    api::UnusedMediaRemoved first, second;
    CHECK(trash.move(s.string(), {entry("Audio Files/a.wav", 1)}, first).reason == UnusedMediaRefusal::None);
    CHECK(trash.purge(s.string(), {first.batch}).reason == UnusedMediaRefusal::None);
    CHECK(trash.move(s.string(), {entry("Audio Files/b.wav", 1)}, second).reason == UnusedMediaRefusal::None);
    CHECK(second.batch != first.batch);
    CHECK(trash.purge(s.string(), {first.batch}).reason == UnusedMediaRefusal::NoSuchBatch);
    CHECK(read(s / "Trash" / second.batch / "Audio Files" / "b.wav") == "b");
    // A second engine object on the folder, seeing the batch on disk, also
    // never issues its name.
    SessionTrash other(fixed_clock(&ms));
    write(s / "Audio Files" / "c.wav", "c");
    api::UnusedMediaRemoved third;
    CHECK(other.move(s.string(), {entry("Audio Files/c.wav", 1)}, third).reason == UnusedMediaRefusal::None);
    CHECK(third.batch != second.batch);
    fs::remove_all(s);
}

void test_bad_names_and_missing_batches() {
    const fs::path s = fresh("sonora_trash_names");
    SessionTrash trash;
    for (const char* bad : {"", "..", "../x", "2026-12-07-1630/..", "abc", "2026-12-07-1630-1"}) {
        CHECK(trash.restore(s.string(), bad).reason == UnusedMediaRefusal::BadArgument);
        CHECK(trash.purge(s.string(), {bad}).reason == UnusedMediaRefusal::BadArgument);
    }
    CHECK(trash.purge(s.string(), {}).reason == UnusedMediaRefusal::BadArgument);
    CHECK(trash.purge(s.string(), {"2026-12-07-1630", "2026-12-07-1630"}).reason ==
          UnusedMediaRefusal::BadArgument);
    CHECK(trash.restore(s.string(), "2026-12-07-1630").reason == UnusedMediaRefusal::NoSuchBatch);
    // A folder of the right name without our manifest is not ours.
    fs::create_directories(s / "Trash" / "2026-12-07-1630");
    write(s / "Trash" / "2026-12-07-1630" / "keep.wav", "k");
    CHECK(trash.purge(s.string(), {"2026-12-07-1630"}).reason == UnusedMediaRefusal::NoSuchBatch);
    CHECK(fs::exists(s / "Trash" / "2026-12-07-1630" / "keep.wav"));
    fs::remove_all(s);
}

// Confinement: a path outside the media folders, a symlinked file or
// folder, a symlinked Trash: refused before any rename.
void test_confined_and_no_symlinks() {
    const fs::path s = fresh("sonora_trash_confined");
    const fs::path outside = fs::temp_directory_path() / "sonora_trash_confined_outside";
    fs::remove_all(outside);
    write(outside / "victim.wav", "v");
    write(s / "Song.sonora", "{}");
    write(s / "Audio Files" / "ok.wav", "o");
    fs::create_symlink(outside / "victim.wav", s / "Audio Files" / "link.wav");
    fs::create_directory_symlink(outside, s / "Audio Files" / "dirlink");
    SessionTrash trash;
    api::UnusedMediaRemoved out;
    CHECK(trash.move(s.string(), {entry("Song.sonora", 2)}, out).reason == UnusedMediaRefusal::IoError);
    CHECK(trash.move(s.string(), {entry("Audio Files/../Song.sonora", 2)}, out).reason ==
          UnusedMediaRefusal::IoError);
    CHECK(trash.move(s.string(), {entry("Audio Files/link.wav", 1)}, out).reason ==
          UnusedMediaRefusal::IoError);
    CHECK(trash.move(s.string(), {entry("Audio Files/dirlink/victim.wav", 1)}, out).reason ==
          UnusedMediaRefusal::IoError);
    CHECK(fs::exists(s / "Song.sonora") && fs::is_symlink(s / "Audio Files" / "link.wav"));
    CHECK(read(outside / "victim.wav") == "v");
    CHECK(!fs::exists(s / "Trash") || fs::is_empty(s / "Trash"));

    fs::create_directory_symlink(outside, s / "Trash");
    CHECK(trash.move(s.string(), {entry("Audio Files/ok.wav", 1)}, out).reason == UnusedMediaRefusal::IoError);
    CHECK(fs::exists(s / "Audio Files" / "ok.wav"));
    fs::remove(s / "Trash");
    fs::remove_all(s);
    fs::remove_all(outside);
}

// A file now at a path to restore: nothing moves; a manifest naming a path
// outside the media folders does not read, so nothing moves there either.
void test_restore_conflict_and_tampered_manifest() {
    const fs::path s = fresh("sonora_trash_conflict");
    write(s / "Audio Files" / "a.wav", "old");
    write(s / "Audio Files" / "b.wav", "b");
    uint64_t ms = 1;
    SessionTrash trash(fixed_clock(&ms));
    api::UnusedMediaRemoved out;
    CHECK(trash.move(s.string(), {entry("Audio Files/a.wav", 3), entry("Audio Files/b.wav", 1)}, out).reason ==
          UnusedMediaRefusal::None);
    write(s / "Audio Files" / "b.wav", "new");
    const auto r = trash.restore(s.string(), out.batch);
    CHECK(r.reason == UnusedMediaRefusal::RestoreConflict && r.file == "Audio Files/b.wav");
    CHECK(!fs::exists(s / "Audio Files" / "a.wav"));
    CHECK(read(s / "Audio Files" / "b.wav") == "new");

    const fs::path manifest = s / "Trash" / out.batch / "manifest.json";
    std::string text = read(manifest);
    const std::size_t at = text.find("Audio Files/a.wav");
    CHECK(at != std::string::npos);
    text.replace(at, 17, "Song.sonora");
    write(manifest, text);
    CHECK(trash.restore(s.string(), out.batch).reason == UnusedMediaRefusal::NoSuchBatch);
    CHECK(!fs::exists(s / "Song.sonora"));
    fs::remove_all(s);
}

void test_trash_full() {
    const fs::path s = fresh("sonora_trash_full");
    uint64_t ms = 1;
    SessionTrash trash(fixed_clock(&ms));
    for (std::size_t i = 0; i < api::kMaxTrashBatches; ++i) {
        write(s / "Audio Files" / "f.wav", "f");
        api::UnusedMediaRemoved out;
        if (trash.move(s.string(), {entry("Audio Files/f.wav", 1)}, out).reason != UnusedMediaRefusal::None) {
            CHECK(false);
            break;
        }
    }
    write(s / "Audio Files" / "f.wav", "f");
    api::UnusedMediaRemoved out;
    CHECK(trash.move(s.string(), {entry("Audio Files/f.wav", 1)}, out).reason == UnusedMediaRefusal::TrashFull);
    CHECK(fs::exists(s / "Audio Files" / "f.wav"));
    fs::remove_all(s);
}

// A purge unlinks what its manifest lists and nothing else: a file put into
// the batch folder by hand stays, the batch stays listed, and the refusal
// names the file.
void test_purge_spares_unlisted_files() {
    const fs::path s = fresh("sonora_trash_unlisted");
    write(s / "Audio Files" / "gone.wav", "gone");
    uint64_t ms = 1000;
    SessionTrash trash(fixed_clock(&ms));
    api::UnusedMediaRemoved out;
    CHECK(trash.move(s.string(), {entry("Audio Files/gone.wav", 4)}, out).reason ==
          UnusedMediaRefusal::None);
    const fs::path batch = s / "Trash" / out.batch;
    write(batch / "Audio Files" / "mine.wav", "mine");
    write(batch / "notes.txt", "notes");
    const api::UnusedMediaRefusalInfo r = trash.purge(s.string(), {out.batch});
    CHECK(r.reason == UnusedMediaRefusal::IoError && r.batch == out.batch && r.done == 1);
    CHECK(r.file == "Trash/" + out.batch + "/Audio Files/mine.wav");
    CHECK(!fs::exists(batch / "Audio Files" / "gone.wav"));
    CHECK(read(batch / "Audio Files" / "mine.wav") == "mine");
    CHECK(read(batch / "notes.txt") == "notes");
    api::TrashList l;
    std::string why;
    CHECK(trash.list(s.string(), l, why) && l.batches.size() == 1 && l.batches[0].files == 0);
    fs::remove_all(s);
}

}  // namespace

int main() {
    test_batch_names();
    test_move_restore_purge();
    test_stale_purge_spares_a_newer_batch();
    test_bad_names_and_missing_batches();
    test_confined_and_no_symlinks();
    test_restore_conflict_and_tampered_manifest();
    test_trash_full();
    test_purge_spares_unlisted_files();
    if (failures == 0) std::printf("session_trash: ok\n");
    return failures == 0 ? 0 : 1;
}

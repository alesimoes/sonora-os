// SPDX-License-Identifier: GPL-3.0-or-later
//
// The online cache's life (ADR-0350 §4, plan risk R8): a 0700 directory per
// download under <cache>/online, deleted at the end by default, kept on
// request, leftovers swept at the next start, and deletion refused for
// anything Sonora did not create there; symlinks are never followed.
#include <fstream>
#include <sys/stat.h>

#include "refx_online_test_support.h"
#include "sonora/ui_refx_online/online_cache.h"

using namespace sonora::ui_refx_online;
using namespace sonora::ui_refx_online::test;

namespace {

unsigned mode_of(const fs::path& p) {
    struct stat st {};
    ::lstat(p.c_str(), &st);
    return st.st_mode & 0777;
}

void touch(const fs::path& p, const char* text = "x") { std::ofstream(p) << text; }

int test_create_and_remove() {
    ScratchRoot root;
    OnlineCache cache(root.path.string());
    std::string dir, error;
    CHECK(cache.create(dir, error));
    CHECK(fs::path(dir).parent_path() == fs::path(cache.online_dir()));
    CHECK(is_uuid_name(fs::path(dir).filename().string()));
    CHECK(mode_of(dir) == 0700);
    CHECK(mode_of(cache.online_dir()) == 0700);
    CHECK(fs::exists(fs::path(dir) / kOnlineMarker));
    std::string second;
    CHECK(cache.create(second, error));
    CHECK(second != dir);
    touch(fs::path(dir) / "ref.wav");
    CHECK(cache.release(dir, false));
    CHECK(!fs::exists(dir));
    CHECK(fs::exists(second));
    return 0;
}

int test_keep_and_sweep() {
    ScratchRoot root;
    OnlineCache cache(root.path.string());
    std::string kept, leftover, error;
    CHECK(cache.create(kept, error));
    CHECK(cache.create(leftover, error));
    touch(fs::path(kept) / "ref.wav");
    CHECK(cache.release(kept, true));
    CHECK(fs::exists(fs::path(kept) / "ref.wav"));
    // A crash left `leftover` behind: the next start sweeps it, not the kept one.
    OnlineCache next_start(root.path.string());
    CHECK(next_start.sweep() == 1);
    CHECK(!fs::exists(leftover));
    CHECK(fs::exists(kept));
    CHECK(next_start.clear_all() == 1);
    CHECK(!fs::exists(kept));
    return 0;
}

int test_refuses_what_is_not_ours() {
    ScratchRoot root;
    OnlineCache cache(root.path.string());
    std::string dir, error;
    CHECK(cache.create(dir, error));

    // Outside <cache>/online, though named and marked like ours.
    const fs::path outside = root.path / "elsewhere" / "0f0f0f0f-0f0f-4f0f-8f0f-0f0f0f0f0f0f";
    fs::create_directories(outside);
    touch(outside / kOnlineMarker);
    CHECK(!cache.remove(outside.string()));
    CHECK(fs::exists(outside));

    // In <cache>/online but not a UUID, or a UUID without the marker.
    const fs::path not_uuid = fs::path(cache.online_dir()) / "my-songs";
    fs::create_directories(not_uuid);
    touch(not_uuid / kOnlineMarker);
    CHECK(!cache.remove(not_uuid.string()));
    const fs::path unmarked = fs::path(cache.online_dir()) / "1a1a1a1a-1a1a-4a1a-8a1a-1a1a1a1a1a1a";
    fs::create_directories(unmarked);
    CHECK(!cache.remove(unmarked.string()));
    // A path that climbs out through `..`.
    CHECK(!cache.remove((fs::path(dir) / ".." / ".." / "elsewhere" / outside.filename()).string()));
    CHECK(fs::exists(outside));

    CHECK(cache.sweep() == 1);  // only `dir`
    CHECK(fs::exists(not_uuid) && fs::exists(unmarked) && fs::exists(outside));
    return 0;
}

int test_never_follows_symlinks() {
    ScratchRoot root;
    OnlineCache cache(root.path.string());
    std::string dir, error;
    CHECK(cache.create(dir, error));
    const fs::path precious = root.path / "precious";
    fs::create_directories(precious);
    touch(precious / "take.wav");
    touch(precious / kOnlineMarker);

    // A symlink inside our directory: the link goes, its target stays.
    fs::create_directory_symlink(precious, fs::path(dir) / "link");
    CHECK(cache.remove(dir));
    CHECK(fs::exists(precious / "take.wav"));

    // A UUID-named symlink in <cache>/online pointing at a marked directory.
    const fs::path link = fs::path(cache.online_dir()) / "2b2b2b2b-2b2b-4b2b-8b2b-2b2b2b2b2b2b";
    fs::create_directory_symlink(precious, link);
    CHECK(!cache.remove(link.string()));
    CHECK(cache.sweep() == 0);
    CHECK(fs::exists(precious / "take.wav"));
    return 0;
}

int test_online_dir_symlink_refused() {
    ScratchRoot root;
    const fs::path precious = root.path / "precious";
    fs::create_directories(precious);
    fs::create_directories(root.path / "cache");
    fs::create_directory_symlink(precious, root.path / "cache" / "online");
    OnlineCache cache((root.path / "cache").string());
    std::string dir, error;
    CHECK(!cache.create(dir, error));
    CHECK(!error.empty());
    return 0;
}

}  // namespace

int main() {
    if (int r = test_create_and_remove()) return r;
    if (int r = test_keep_and_sweep()) return r;
    if (int r = test_refuses_what_is_not_ours()) return r;
    if (int r = test_never_follows_symlinks()) return r;
    if (int r = test_online_dir_symlink_refused()) return r;
    std::puts("refx online cache: ok");
    return 0;
}

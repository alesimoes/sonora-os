// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library, in use: one entry feeds two amps (two tracks) from
// the library's one file; an entry whose file is gone is still listed, marked
// missing, the amp that is offered it keeps playing and says why, and
// pointing at the file again brings it back only when it is the same bytes;
// rename changes the card and nothing else; remove asks first when the open
// session uses the entry.
//
//   test_native_ampcab_library_use <ampcab tests/data>
#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "shared_library_support.h"
#include "sonora/ampcab/shared_library.h"
#include "sonora/native/amp.h"
#include "sonora/native/files.h"

namespace {

using namespace sonora;
using namespace library_test;
using ampcab::ImportInfo;
using ampcab::ImportResult;
using ampcab::LibraryEntry;
using ampcab::LibraryKind;
using ampcab::SharedLibrary;

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

// One 128-sample block of a tone through `amp`; the largest difference from the input.
double block_change(native::Amp& amp) {
    std::vector<float> x(128), y(128);
    double worst = 0.0;
    for (int k = 0; k < 40; ++k) {
        for (int i = 0; i < 128; ++i)
            x[static_cast<std::size_t>(i)] = 0.3f * static_cast<float>(std::sin(0.03 * (k * 128 + i)));
        y = x;
        const float* in[1] = {y.data()};
        float* out[1] = {y.data()};
        amp.process(native::AudioBuffers{in, out, nullptr, 1, 0, 128}, nullptr, 0, native::Transport{});
        for (std::size_t i = 0; i < 128; ++i) {
            if (!std::isfinite(y[i])) return -1.0;
            worst = std::max(worst, std::fabs(static_cast<double>(y[i]) - x[i]));
        }
    }
    return worst;
}

std::unique_ptr<native::Amp> prepared_amp() {
    auto amp = native::make_amp();
    // The class-E gate is the machine's, tested with the amp; here every load must go through.
    amp->set_budget(native::amp::Budget{1e12, 1e12});
    amp->prepare(48000.0, 128, 1);
    return amp;
}

int test_one_entry_two_tracks(const std::string& data) {
    Scratch s("two");
    const SharedLibrary lib(s.path("lib"));
    const ImportResult in = lib.import_file(data + "/lstm_1x16.nam", ImportInfo{});
    CHECK(in.ok);
    auto a = prepared_amp(), b = prepared_amp();
    std::string error;
    CHECK(a->files()->load(0, in.entry.path, error));
    CHECK(b->files()->load(0, in.entry.path, error));
    // Both name the library's file: no copy per track.
    CHECK(a->files()->path(0) == in.entry.path && b->files()->path(0) == in.entry.path);
    CHECK(block_change(*a) > 1e-3 && block_change(*b) > 1e-3);  // the capture is heard on both
    std::size_t files = 0;
    for (fs::recursive_directory_iterator it(s.dir / "lib"), end; it != end; ++it) files += it->is_regular_file();
    CHECK(files == 2);  // still one capture and its card
    return 0;
}

int test_missing_file_does_not_break_the_session(const std::string& data) {
    Scratch s("missing");
    const SharedLibrary lib(s.path("lib"));
    const ImportResult in = lib.import_file(data + "/lstm_1x16.nam", ImportInfo{});
    CHECK(in.ok);
    const std::string sha = in.entry.sha256;
    fs::remove(in.entry.path);  // another machine: the card travelled, the file did not

    LibraryEntry e;
    CHECK(lib.find(sha, e) && !e.present);  // listed, marked missing
    CHECK(lib.list(LibraryKind::Nam).size() == 1);

    // The amp is offered the missing file: it refuses with the reason, keeps
    // running and passes the input.
    auto amp = prepared_amp();
    std::string error;
    CHECK(!amp->files()->load(0, e.path, error));
    CHECK(!error.empty());
    CHECK(block_change(*amp) == 0.0);

    // Pointing at another file is refused; at the same bytes, accepted.
    ImportResult r = lib.relink(sha, data + "/feather.nam", ImportInfo{});
    CHECK(!r.ok && has(r.message, "not the file the session used"));
    CHECK(lib.find(sha, e) && !e.present);
    r = lib.relink(sha, data + "/lstm_1x16.nam", ImportInfo{});
    CHECK(r.ok && r.entry.sha256 == sha);
    CHECK(lib.find(sha, e) && e.present);
    CHECK(amp->files()->load(0, e.path, error));
    CHECK(block_change(*amp) > 1e-3);
    return 0;
}

int test_rename_and_remove(const std::string& data) {
    Scratch s("edit");
    const SharedLibrary lib(s.path("lib"));
    const ImportResult in = lib.import_file(data + "/lstm_1x16.nam", ImportInfo{});
    CHECK(in.ok);
    const std::string sha = in.entry.sha256;
    const std::string before = read_all(in.entry.path);
    std::string why;
    CHECK(lib.rename(sha, "Crunch, neck pickup", why));
    LibraryEntry e;
    CHECK(lib.find(sha, e) && e.name == "Crunch, neck pickup" && e.path == in.entry.path);
    CHECK(read_all(e.path) == before);  // the name lives in the card, never in the file
    CHECK(!lib.rename(sha, "", why) && !why.empty());
    CHECK(!lib.rename(sha, std::string(200, 'x'), why));
    CHECK(!lib.rename(std::string(64, '0'), "x", why) && has(why, "not in the library"));

    // In use by the open session: refused with the consequence, until the
    // operator has been asked.
    const std::set<std::string> in_use = {sha};
    CHECK(!lib.remove(sha, in_use, false, why));
    CHECK(has(why, "Crunch, neck pickup") && has(why, "used by a plug-in of the open session"));
    CHECK(lib.find(sha, e) && e.present);
    CHECK(lib.remove(sha, in_use, true, why));
    CHECK(!lib.find(sha, e) && !fs::exists(in.entry.path));
    CHECK(lib.list(LibraryKind::Nam).empty());
    // Not in use: no question to ask.
    const ImportResult again = lib.import_file(data + "/lstm_1x16.nam", ImportInfo{});
    CHECK(again.ok && !again.already_there);
    CHECK(lib.remove(sha, {}, false, why));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_native_ampcab_library_use <ampcab tests/data>\n");
        return 2;
    }
    const std::string data = argv[1];
    if (test_one_entry_two_tracks(data) != 0) return 1;
    if (test_missing_file_does_not_break_the_session(data) != 0) return 1;
    if (test_rename_and_remove(data) != 0) return 1;
    std::puts("native_ampcab_library_use: ok");
    return 0;
}

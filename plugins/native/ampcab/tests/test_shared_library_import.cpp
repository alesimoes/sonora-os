// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library, importing: a capture and a response go in under
// their sha256 with a card; the same bytes twice are one entry; a capture of
// a format the reader does not take, a damaged one, a compressed or cut WAV
// and a file that is neither are refused with the cause and the next step,
// and nothing of them is left in the library; a whole folder is imported file
// by file; the licence the operator gave is what the card says.
//
//   test_native_ampcab_library_import <ampcab tests/data>
#include <string>

#include "shared_library_support.h"
#include "sonora/ampcab/shared_library.h"
#include "sonora/sha256.h"

namespace {

using namespace sonora;
using namespace library_test;
using ampcab::ImportInfo;
using ampcab::ImportResult;
using ampcab::LibraryKind;
using ampcab::LibraryLicence;
using ampcab::SharedLibrary;

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

std::size_t files_in(const fs::path& dir) {
    std::size_t n = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file()) ++n;
    return n;
}

int test_import_and_dedup(const std::string& data) {
    Scratch s("import");
    const SharedLibrary lib(s.path("lib"));
    ImportInfo info;
    info.name = "Clean combo, bright";
    info.licence = LibraryLicence::CreativeCommons;
    info.licence_text = "CC BY 4.0";
    info.origin = "https://example.org/pack";
    const std::string bytes = read_all(data + "/lstm_1x16.nam");
    const ImportResult a = lib.import_file(data + "/lstm_1x16.nam", info);
    CHECK(a.ok && !a.already_there);
    CHECK(a.entry.sha256 == sha256_hex(bytes));
    CHECK(a.entry.relative_path == "nam/" + a.entry.sha256 + ".nam");
    CHECK(read_all(a.entry.path) == bytes);  // the bytes, untouched
    CHECK(has(a.entry.format, "LSTM") && a.entry.sample_rate > 0.0);

    // The card is what a later list reads back.
    ampcab::LibraryEntry e;
    CHECK(lib.find(a.entry.sha256, e));
    CHECK(e.name == "Clean combo, bright" && e.licence == LibraryLicence::CreativeCommons);
    CHECK(e.licence_text == "CC BY 4.0" && e.origin == "https://example.org/pack");
    CHECK(e.bytes == bytes.size() && e.present);

    // The same bytes under another file name and another licence claim: one
    // entry, nothing written, the first card stays.
    write_all(s.path("again/renamed copy.nam"), bytes);
    ImportInfo other;
    other.licence = LibraryLicence::Own;
    const std::size_t before = files_in(s.dir / "lib");
    const ImportResult b = lib.import_file(s.path("again/renamed copy.nam"), other);
    CHECK(b.ok && b.already_there && b.entry.sha256 == a.entry.sha256);
    CHECK(has(b.message, "already in the library"));
    CHECK(files_in(s.dir / "lib") == before && before == 2);  // the file and its card
    CHECK(lib.list(LibraryKind::Nam).size() == 1);
    CHECK(lib.find(a.entry.sha256, e) && e.licence == LibraryLicence::CreativeCommons);

    // No licence given is unknown, and stays unknown.
    const ImportResult c = lib.import_file(data + "/feather.nam", ImportInfo{});
    CHECK(c.ok && c.entry.licence == LibraryLicence::Unknown && c.entry.name == "feather");
    return 0;
}

int test_refusals_say_cause_and_next_step(const std::string& data) {
    Scratch s("refuse");
    const SharedLibrary lib(s.path("lib"));
    const std::string good = read_all(data + "/lstm_1x16.nam");

    // A newer generation of the format: an architecture the fixed kernels do not run.
    std::string newer = good;
    const std::size_t at = newer.find("\"LSTM\"");
    CHECK(at != std::string::npos);
    newer.replace(at, 6, "\"A2\"");
    write_all(s.path("in/newer.nam"), newer);
    ImportResult r = lib.import_file(s.path("in/newer.nam"), ImportInfo{});
    CHECK(!r.ok);
    CHECK(has(r.message, "newer.nam: not imported"));
    CHECK(has(r.message, "0.5.x and 0.6.x") && has(r.message, "A1") && has(r.message, "download that version"));
    CHECK(has(r.message, "architecture 'A2' is not supported"));  // the reader's own sentence too

    // Half a download.
    write_all(s.path("in/cut.nam"), good.substr(0, good.size() / 2));
    r = lib.import_file(s.path("in/cut.nam"), ImportInfo{});
    CHECK(!r.ok && has(r.message, "damaged") && has(r.message, "download it again"));

    // Not a WAV at all, a compressed one, one cut short, and a take.
    write_all(s.path("in/text.wav"), "this is not audio");
    r = lib.import_file(s.path("in/text.wav"), ImportInfo{});
    CHECK(!r.ok && has(r.message, "not a WAV file") && has(r.message, "export the response as WAV"));
    write_all(s.path("in/compressed.wav"), wav_bytes(0.2, 48000, 1, 85));
    r = lib.import_file(s.path("in/compressed.wav"), ImportInfo{});
    CHECK(!r.ok && has(r.message, "compressed"));
    const std::string whole = wav_bytes(0.2, 48000, 1);
    write_all(s.path("in/short.wav"), whole.substr(0, whole.size() - 1000));
    r = lib.import_file(s.path("in/short.wav"), ImportInfo{});
    CHECK(!r.ok && has(r.message, "cut short") && has(r.message, "download it again"));
    write_all(s.path("in/take.wav"), wav_bytes(31.0, 8000, 1));
    r = lib.import_file(s.path("in/take.wav"), ImportInfo{});
    CHECK(!r.ok && has(r.message, "not a cabinet response"));

    // Another kind of file, and one that is gone.
    write_all(s.path("in/notes.txt"), "x");
    r = lib.import_file(s.path("in/notes.txt"), ImportInfo{});
    CHECK(!r.ok && has(r.message, ".nam") && has(r.message, ".wav"));
    r = lib.import_file(s.path("in/missing.nam"), ImportInfo{});
    CHECK(!r.ok && has(r.message, "cannot be read"));

    // None of it reached the library.
    CHECK(files_in(s.dir / "lib") == 0);
    return 0;
}

int test_response_and_folder(const std::string& data) {
    Scratch s("folder");
    const SharedLibrary lib(s.path("lib"));
    write_all(s.path("pack/cabs/4x12 dark.wav"), wav_bytes(1.5, 44100, 2));
    write_all(s.path("pack/cabs/1x12 open.wav"), wav_bytes(0.2, 48000, 1));
    write_all(s.path("pack/readme.txt"), "licence: see the site");
    write_all(s.path("pack/amps/a.nam"), read_all(data + "/lstm_1x16.nam"));
    write_all(s.path("pack/amps/broken.nam"), "{");
    ImportInfo info;
    info.licence = LibraryLicence::Other;
    info.licence_text = "free for personal use";
    const std::vector<ImportResult> all = lib.import_folder(s.path("pack"), info);
    CHECK(all.size() == 4);  // the text file is not offered, the broken capture is, and is refused
    int ok = 0, refused = 0;
    for (const ImportResult& r : all) (r.ok ? ok : refused) += 1;
    CHECK(ok == 3 && refused == 1);

    const std::vector<ampcab::LibraryEntry> irs = lib.list(LibraryKind::Ir);
    CHECK(irs.size() == 2 && irs[0].name == "1x12 open" && irs[1].name == "4x12 dark");
    CHECK(irs[1].channels == 2 && irs[1].sample_rate == 44100.0 && irs[1].seconds > 1.49 && irs[1].seconds < 1.51);
    CHECK(irs[1].licence == LibraryLicence::Other && irs[1].licence_text == "free for personal use");
    CHECK(irs[1].relative_path == "ir/" + irs[1].sha256 + ".wav");
    // What the cabinet will do with a long stereo response is said at import.
    for (const ImportResult& r : all) {
        if (!r.ok || r.entry.name != "4x12 dark") continue;
        CHECK(has(r.message, "uses the first") && has(r.message, "first second") && has(r.message, "44100 Hz"));
    }
    // Search by name, whatever the case.
    CHECK(lib.list(LibraryKind::Ir, "DARK").size() == 1 && lib.list(LibraryKind::Ir, "none").empty());

    // A folder with nothing to import says so.
    fs::create_directories(s.dir / "empty");
    const std::vector<ImportResult> none = lib.import_folder(s.path("empty"), info);
    CHECK(none.size() == 1 && !none[0].ok && has(none[0].message, "no .nam or .wav"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_native_ampcab_library_import <ampcab tests/data>\n");
        return 2;
    }
    const std::string data = argv[1];
    if (test_import_and_dedup(data) != 0) return 1;
    if (test_refusals_say_cause_and_next_step(data) != 0) return 1;
    if (test_response_and_folder(data) != 0) return 1;
    std::puts("native_ampcab_library_import: ok");
    return 0;
}

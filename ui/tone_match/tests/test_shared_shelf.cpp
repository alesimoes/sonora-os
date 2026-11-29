// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared tone library as the Library tab shows it (shared_shelf.h), over
// the real store in a scratch folder: importing several files and a folder
// at once with one refusal that names its file and cause; the rows, the
// search and the licence and origin the operator gave; rename; remove with
// the in-use question; and re-linking a lost file by its sha256.
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/ui_tone_match/shared_shelf.h"

using namespace sonora;
using namespace sonora::ui_tone_match;
namespace fs = std::filesystem;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

struct Scratch {
    fs::path dir;
    explicit Scratch(const char* tag) {
        std::error_code ec;
        dir = fs::temp_directory_path(ec) / ("sonora-shelf-" + std::string(tag) + "-" + std::to_string(::getpid()));
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "in" / "pack" / "deep", ec);
    }
    ~Scratch() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    std::string in(const std::string& name) const { return (dir / "in" / name).string(); }
    std::string lib() const { return (dir / "library").string(); }
};

std::string read_all(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

void write_all(const std::string& path, const std::string& bytes) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string net(const char* name) { return read_all(std::string(SONORA_SHELF_TEST_DATA) + "/" + name + ".nam"); }

// A mono PCM16 WAV, 48 kHz, `frames` long, one impulse.
std::string wav(std::uint32_t frames) {
    std::string w;
    const auto p32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<char>(v >> (8 * i))); };
    const auto p16 = [&](std::uint16_t v) { w.push_back(static_cast<char>(v)); w.push_back(static_cast<char>(v >> 8)); };
    w += "RIFF";
    p32(36 + frames * 2);
    w += "WAVEfmt ";
    p32(16);
    p16(1);
    p16(1);
    p32(48000);
    p32(96000);
    p16(2);
    p16(16);
    w += "data";
    p32(frames * 2);
    for (std::uint32_t i = 0; i < frames; ++i) p16(i == 0 ? 16000 : 0);
    return w;
}

const ShelfImportLine* line_for(const ShelfImportReport& r, const std::string& file) {
    for (const ShelfImportLine& l : r.lines)
        if (l.file == file) return &l;
    return nullptr;
}

int test_files_and_a_folder_import_together_and_a_refusal_names_its_file() {
    Scratch s("import");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("room.wav"), wav(4800));
    write_all(s.in("pack/deep/lead.nam"), net("mixed"));
    write_all(s.in("pack/broken.nam"), "{\"version\": \"0.5.4\", \"architecture\": \"WaveNet\"");
    write_all(s.in("pack/readme.txt"), "not a tone file");
    SharedShelf shelf(s.lib());
    CHECK(shelf.available());

    ampcab::ImportInfo info;
    info.licence = ampcab::LibraryLicence::CreativeCommons;
    info.licence_text = "CC BY 4.0";
    info.origin = "my own reamp, 2026";
    const ShelfImportReport r = shelf.import_paths({s.in("crunch.nam"), s.in("room.wav"), s.in("pack")}, info);
    CHECK(r.imported == 3 && r.refused == 1 && r.already_there == 0);
    CHECK(r.lines.size() == 4);  // the .txt is not a tone file: not listed, not refused
    CHECK(r.summary == "3 imported, 1 refused (each says why below).");
    const ShelfImportLine* bad = line_for(r, "broken.nam");
    CHECK(bad != nullptr && !bad->ok && bad->text.size() > 20);  // the store's cause and next step
    CHECK(line_for(r, "lead.nam") != nullptr && line_for(r, "lead.nam")->ok);
    CHECK(line_for(r, "crunch.nam")->text == "Imported as \"crunch\".");

    // The same files again: nothing is stored twice, and it is said.
    const ShelfImportReport again = shelf.import_paths({s.in("crunch.nam"), s.in("room.wav")}, info);
    CHECK(again.imported == 0 && again.already_there == 2 && again.refused == 0);
    CHECK(again.summary == "0 imported, 2 already in the library.");
    CHECK(line_for(again, "crunch.nam")->text == "Already in the library as \"crunch\"; nothing was copied.");

    // A folder with nothing to import, and nothing at all.
    fs::create_directories(s.dir / "in" / "empty");
    const ShelfImportReport none = shelf.import_paths({s.in("empty")}, info);
    CHECK(none.refused == 1 && none.lines[0].text == "No .nam or .wav file in this folder.");
    CHECK(shelf.import_paths({}, info).summary == "Nothing to import: no .nam or .wav file was given or found.");
    return 0;
}

int test_rows_search_and_what_the_operator_said() {
    Scratch s("rows");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("lead.nam"), net("mixed"));
    write_all(s.in("room.wav"), wav(4800));
    SharedShelf shelf(s.lib());
    ampcab::ImportInfo info;
    info.licence = ampcab::LibraryLicence::Own;
    info.origin = "studio B";
    CHECK(shelf.import_paths({s.in("crunch.nam"), s.in("lead.nam"), s.in("room.wav")}, info).imported == 3);

    const std::vector<ShelfRow> nams = shelf.rows(ampcab::LibraryKind::Nam, "", {});
    CHECK(nams.size() == 2 && nams[0].name == "crunch" && nams[1].name == "lead");
    CHECK(nams[0].kind == "nam" && nams[0].present && !nams[0].in_use);
    CHECK(nams[0].licence == "Own recording" && nams[0].origin == "studio B");
    CHECK(nams[0].detail.find("48 kHz") != std::string::npos);
    const std::vector<ShelfRow> irs = shelf.rows(ampcab::LibraryKind::Ir, "", {});
    CHECK(irs.size() == 1 && irs[0].kind == "ir" && irs[0].detail.find("mono, 0.10 s") != std::string::npos);
    // Search, case-insensitive; in use is the session's word.
    const std::vector<ShelfRow> found = shelf.rows(ampcab::LibraryKind::Nam, "LEA", {nams[1].sha256});
    CHECK(found.size() == 1 && found[0].name == "lead" && found[0].in_use);
    CHECK(shelf.rows(ampcab::LibraryKind::Nam, "nothing like it", {}).empty());
    // A licence nobody stated is shown as unknown, with the operator's note kept.
    CHECK(shelf_licence_label(ampcab::LibraryLicence::Unknown, "") == "Licence unknown");
    CHECK(shelf_licence_label(ampcab::LibraryLicence::Other, "pack terms") == "Other licence: pack terms");
    return 0;
}

int test_rename_and_remove_with_the_in_use_question() {
    Scratch s("remove");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("lead.nam"), net("mixed"));
    SharedShelf shelf(s.lib());
    CHECK(shelf.import_paths({s.in("crunch.nam"), s.in("lead.nam")}, {}).imported == 2);
    std::vector<ShelfRow> rows = shelf.rows(ampcab::LibraryKind::Nam, "", {});
    const std::string crunch = rows[0].sha256, lead = rows[1].sha256;

    std::string why;
    CHECK(shelf.rename(crunch, "Clean crunch", why));
    CHECK(shelf.rows(ampcab::LibraryKind::Nam, "clean", {}).size() == 1);
    CHECK(!shelf.rename(crunch, "", why) && !why.empty());  // an empty name is refused with the reason

    // In use: asked first, and nothing goes until the operator confirms.
    const std::set<std::string> in_use = {crunch};
    std::string text;
    CHECK(shelf.remove(crunch, in_use, false, text) == ShelfRemove::NeedsConfirm);
    CHECK(text.find("\"Clean crunch\" is used by an insert of this session.") == 0);
    CHECK(text.find("Remove it from the library anyway?") != std::string::npos);
    CHECK(shelf.rows(ampcab::LibraryKind::Nam, "", in_use).size() == 2);
    CHECK(shelf.remove(crunch, in_use, true, text) == ShelfRemove::Removed);
    // Not in use: no question.
    CHECK(shelf.remove(lead, in_use, false, text) == ShelfRemove::Removed);
    CHECK(shelf.rows(ampcab::LibraryKind::Nam, "", in_use).empty());
    CHECK(shelf.remove(lead, in_use, false, text) == ShelfRemove::Refused && !text.empty());  // already gone
    return 0;
}

int test_a_lost_file_is_listed_and_relinked_only_by_its_own_bytes() {
    Scratch s("relink");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("other.nam"), net("mixed"));
    SharedShelf shelf(s.lib());
    ampcab::ImportInfo info;
    info.licence = ampcab::LibraryLicence::Mit;
    info.origin = "a friend's pack";
    CHECK(shelf.import_paths({s.in("crunch.nam")}, info).imported == 1);
    const std::string sha = shelf.rows(ampcab::LibraryKind::Nam, "", {})[0].sha256;
    // The file goes, the card stays: listed, said, never loaded.
    std::error_code ec;
    fs::remove(fs::path(s.lib()) / "nam" / (sha + ".nam"), ec);
    std::vector<ShelfRow> rows = shelf.rows(ampcab::LibraryKind::Nam, "", {});
    CHECK(rows.size() == 1 && !rows[0].present);
    CHECK(rows[0].detail == "FILE MISSING: re-link it or import the same file again");
    // Another file is not that item, whatever it is called.
    const ShelfImportLine wrong = shelf.relink(sha, s.in("other.nam"));
    CHECK(!wrong.ok && !wrong.text.empty());
    CHECK(!shelf.rows(ampcab::LibraryKind::Nam, "", {})[0].present);
    const ShelfImportLine right = shelf.relink(sha, s.in("crunch.nam"));
    CHECK(right.ok && right.text == "Re-linked: \"crunch\" is back in the library.");
    rows = shelf.rows(ampcab::LibraryKind::Nam, "", {});
    CHECK(rows.size() == 1 && rows[0].present && rows[0].licence == "MIT" && rows[0].origin == "a friend's pack");
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_files_and_a_folder_import_together_and_a_refusal_names_its_file();
    rc |= test_rows_search_and_what_the_operator_said();
    rc |= test_rename_and_remove_with_the_in_use_question();
    rc |= test_a_lost_file_is_listed_and_relinked_only_by_its_own_bytes();
    if (!rc) std::puts("ui_tone_match shared shelf: ok");
    return rc;
}

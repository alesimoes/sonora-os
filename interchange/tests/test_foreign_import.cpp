// SPDX-License-Identifier: GPL-3.0-or-later
// import_foreign, the library call behind File > Import > Session: which
// formats this build reads and why not, a refusal that names the missing
// library, a failed import that leaves no half session, and (with the readers
// built) the AAF and PTX fixtures converted end to end. Exit 77 is ctest's SKIP.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "sonora/interchange/foreign_import.h"

using namespace sonora::interchange;
namespace fs = std::filesystem;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

namespace {

bool mentions(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

void write(const fs::path& p, const std::string& bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream(p.string(), std::ios::binary) << bytes;
}

void support_lists_every_format() {
    const std::vector<FormatSupport> all = foreign_format_support();
    CHECK(all.size() == 4);
    const FormatSupport* mid = foreign_format_for(all, "/x/Song.MIDI");
    CHECK(mid && mid->extension == ".mid" && mid->available);
    const FormatSupport* omf = foreign_format_for(all, "a.omf");
    CHECK(omf && omf->available);
    CHECK(foreign_format_for(all, "a.wav") == nullptr);
    for (const FormatSupport& f : all) {
        // An unavailable format says what is missing and how to build it.
        CHECK(f.available || (!f.missing.empty() && mentions(f.how_to_enable, "-DSONORA_WITH_")));
    }
}

void refuses_what_it_cannot_read(const fs::path& root) {
    ForeignImportResult r;
    CHECK(!import_foreign((root / "a.wav").string(), (root / "n" / "n.sonora").string(), r));
    CHECK(mentions(r.error, "not a .ptx"));

    const std::vector<FormatSupport> all = foreign_format_support();
    for (const FormatSupport& f : all) {
        if (f.available) continue;
        const fs::path in = root / ("in" + f.extension);
        write(in, "x");
        CHECK(!import_foreign(in.string(), (root / "off" / "off.sonora").string(), r));
        CHECK(mentions(r.error, f.missing.c_str()));
        CHECK(!fs::exists(root / "off"));
    }
}

void failed_import_leaves_no_half_session(const fs::path& root) {
    write(root / "junk.mid", "not midi");
    ForeignImportResult r;
    CHECK(!import_foreign((root / "junk.mid").string(), (root / "made" / "made.sonora").string(), r));
    CHECK(!r.error.empty());
    CHECK(!fs::exists(root / "made"));
    // A folder that was there before is the operator's, and stays.
    fs::create_directories(root / "kept");
    CHECK(!import_foreign((root / "junk.mid").string(), (root / "kept" / "kept.sonora").string(), r));
    CHECK(fs::exists(root / "kept"));
}

bool has_wav(const fs::path& dir) {
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(dir, ec))
        if (e.path().extension() == ".wav") return true;
    return false;
}

int aaf_fixture_converts(const fs::path& root) {
    const fs::path in = fs::path(SONORA_AAF_FIXTURE_DIR) / "PT_WAV_External.aaf";
    if (!fs::exists(in)) return 77;
    ForeignImportResult r;
    int copies = 0;
    const fs::path dest = root / "pt" / "pt.sonora";
    const bool ok = import_foreign(in.string(), dest.string(), r,
                                   [&](const std::string& stage, int, int) {
                                       if (stage == "Copying audio") ++copies;
                                   });
    // Held in a local: foreign_format_for points into the vector it is given.
    const std::vector<FormatSupport> support = foreign_format_support();
    const FormatSupport* aaf = foreign_format_for(support, in.string());
    if (!aaf->available) {
        CHECK(!ok && mentions(r.error, "LibAAF") && mentions(r.error, "SONORA_WITH_LIBAAF"));
        return 0;
    }
    if (!ok) std::printf("aaf: %s\n", r.error.c_str());
    CHECK(ok);
    CHECK(r.session_file == dest.string() && fs::exists(dest));
    CHECK(r.summary.tracks >= 1 && r.summary.clips >= 1);
    CHECK(copies >= 1);
    CHECK(has_wav(root / "pt" / "Audio Files"));
    return 0;
}

int ptx_fixture_converts(const fs::path& root) {
    const fs::path in = fs::path(SONORA_PTX_FIXTURE_DIR) / "RegionTest.ptx";
    if (!fs::exists(in)) return 77;
    ForeignImportResult r;
    const bool ok = import_foreign(in.string(), (root / "rt" / "rt.sonora").string(), r);
    const std::vector<FormatSupport> support = foreign_format_support();
    const FormatSupport* ptx = foreign_format_for(support, in.string());
    if (!ptx->available) {
        CHECK(!ok && mentions(r.error, "libptformat") && mentions(r.error, "SONORA_WITH_LIBPTFORMAT"));
        return 0;
    }
    // The fixture's audio is not shipped: the import either converts it or
    // names the missing file, and never leaves a half session either way.
    if (ok) CHECK(r.summary.tracks >= 1);
    else CHECK(!r.error.empty() && !fs::exists(root / "rt"));
    return 0;
}

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora_foreign_import";
    fs::remove_all(root);
    fs::create_directories(root);
    support_lists_every_format();
    refuses_what_it_cannot_read(root);
    failed_import_leaves_no_half_session(root);
    const int aaf = aaf_fixture_converts(root);
    const int ptx = ptx_fixture_converts(root);
    fs::remove_all(root);
    if (fails) return 1;
    return (aaf == 77 && ptx == 77) ? 77 : 0;
}

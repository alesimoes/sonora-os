// SPDX-License-Identifier: GPL-3.0-or-later
// Registered only with SONORA_WITH_LIBPTFORMAT. The failure paths, then two real
// sessions from libptformat's own test set (tests/fixtures/README.txt). Exit 77
// is ctest's SKIP code: missing fixtures show as skipped, never as a pass.
#include <cstdio>
#include <filesystem>

#include "../src/ptx_libptformat_reader.h"

using namespace sonora::interchange;

static int fails = 0;
#define CHECK(c)                                             \
    do {                                                     \
        if (!(c)) {                                          \
            std::printf("FAIL line %d: %s\n", __LINE__, #c); \
            ++fails;                                         \
        }                                                    \
    } while (0)

int main() {
    namespace fs = std::filesystem;
    LibPtformatReader reader;
    PtxDocument doc;
    std::string err;
    CHECK(!reader.read("does-not-exist.ptx", doc, err));
    CHECK(err.find("does-not-exist.ptx") != std::string::npos);

    const fs::path junk = fs::temp_directory_path() / "sonora_not_a_session.ptx";
    if (std::FILE* f = std::fopen(junk.string().c_str(), "wb")) {
        std::fputs("junk", f);
        std::fclose(f);
    }
    err.clear();
    CHECK(!reader.read(junk.string(), doc, err));
    CHECK(!err.empty());
    fs::remove(junk);

    PtxDocument m;
    m.sources.push_back({"kick", "no-such-kick.wav", 10});
    err.clear();
    ConversionReport mrep;
    CHECK(copy_ptx_media(m, ".", (fs::temp_directory_path() / "sonora_ptx_media").string(), mrep, err));
    CHECK(m.sources.empty());
    CHECK(mrep.dropped.size() == 1 && mrep.dropped[0].find("no-such-kick.wav") != std::string::npos);

    CHECK(make_ptx_importer()->can_read("a.ptx"));

    const fs::path dir = fs::path(FIXTURE_DIR);
    if (!fs::exists(dir / "RegionTest.ptx")) {
        std::printf("SKIP: fixtures under %s are missing\n", dir.string().c_str());
        return 77;
    }
    // libptformat tests/t.12/basicaudio lists 1034013/1404081 at a 48 kHz target;
    // the session is 44.1 kHz and we read it at its own rate: x 44100/48000.
    PtxDocument rt;
    err.clear();
    CHECK(reader.read((dir / "RegionTest.ptx").string(), rt, err));
    CHECK(rt.sample_rate == 44100);
    CHECK(rt.sources.size() == 1);
    CHECK(!rt.sources.empty() && rt.sources[0].name == "region_name_WAV.wav");
    CHECK(!rt.sources.empty() && rt.sources[0].length_samples == 5910132);
    bool found = false;
    for (const PtxTrack& t : rt.tracks) {
        if (t.name != "Audio 3" || t.regions.empty()) continue;
        found = true;
        CHECK(t.regions[0].start_samples == 950000);
        CHECK(t.regions[0].offset_samples == 950000);
        CHECK(t.regions[0].length_samples == 1290000);
    }
    CHECK(found);

    PtxDocument mxf;
    err.clear();
    CHECK(reader.read((dir / "TestMXF.ptx").string(), mxf, err));
    CHECK(mxf.sample_rate == 48000);
    CHECK(mxf.sources.size() == 1 && mxf.sources[0].name == "sine.mxf");
    CHECK(mxf.tracks.size() == 1 && mxf.tracks[0].regions.size() == 1);
    CHECK(mxf.tracks.size() == 1 && mxf.tracks[0].regions[0].start_samples == 226560);
    return fails ? 1 : 0;
}

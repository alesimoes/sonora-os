// SPDX-License-Identifier: GPL-3.0-or-later
// Regression: libptformat listed crossfades as kick clips on bass, guitar and
// tom tracks, each on the start of a real clip; the import must drop them and
// say so, and never drop a track's own clip.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/ptx_artefacts.h"

using namespace sonora::interchange;

static int fails = 0;
#define CHECK(c)                                             \
    do {                                                     \
        if (!(c)) {                                          \
            std::printf("FAIL line %d: %s\n", __LINE__, #c); \
            ++fails;                                         \
        }                                                    \
    } while (0)

namespace {

PtxRegion at(std::uint32_t source, std::uint64_t start, const std::string& name) {
    PtxRegion r;
    r.source_index = source;
    r.start_samples = start;
    r.length_samples = 1000;
    r.name = name;
    return r;
}

PtxTrack track(const std::string& name, std::vector<PtxRegion> regions) {
    PtxTrack t;
    t.name = name;
    t.regions = std::move(regions);
    return t;
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// 0 BaixoM_14, 1 BaixoM_52, 2 BMB_20, 3 BMB.dup1_07, 4 BMB.dup1_03, 5 CX_45
PtxDocument session() {
    PtxDocument d;
    for (const char* f : {"BaixoM_14.wav", "BaixoM_52.wav", "BMB_20.wav", "BMB.dup1_07.wav",
                          "BMB.dup1_03.wav", "CX_45.wav"})
        d.sources.push_back({f, f, 100000});
    d.tracks.push_back(track("BaixoM", {at(0, 0, "BaixoM_14"), at(2, 4000, "BMB_20"),
                                        at(1, 4000, "BaixoM_52"), at(0, 9000, "BaixoM_14")}));
    d.tracks.push_back(track("BMB", {at(2, 0, "BMB_20"), at(2, 5000, "BMB_20")}));
    // Both clips at 7000 are the track's own family: both stay.
    d.tracks.push_back(track("BMB.dup1", {at(3, 0, "a"), at(3, 7000, "b"), at(4, 7000, "c")}));
    // Every clip at 3000 is foreign to the track: none goes.
    d.tracks.push_back(track("CXVerb", {at(5, 0, "CX_45"), at(2, 3000, "BMB_20"),
                                        at(3, 3000, "BMB.dup1_07")}));
    return d;
}

}  // namespace

int main() {
    CHECK(ptx_source_family("BMB.dup1_07.wav") == "bmb");
    CHECK(ptx_source_family("Guit_13 R.wav") == "guit");
    {
        PtxDocument d = session();
        drop_decoder_artefacts(d);
        CHECK(d.tracks[0].regions.size() == 3);
        for (const auto& r : d.tracks[0].regions) CHECK(r.name != "BMB_20");
        CHECK(d.tracks[1].regions.size() == 2);
        CHECK(d.tracks[2].regions.size() == 3);
        CHECK(d.tracks[3].regions.size() == 3);
        CHECK(d.unsupported.size() == 1);
        const std::string line = d.unsupported.empty() ? std::string() : d.unsupported[0];
        CHECK(has(line, "1 decoder artefact"));
        CHECK(has(line, "'BaixoM'"));
        CHECK(has(line, "BMB_20"));
    }
    {  // a clean session is left alone
        PtxDocument d = session();
        d.tracks.erase(d.tracks.begin());
        d.tracks.pop_back();
        d.tracks[1].regions.pop_back();
        drop_decoder_artefacts(d);
        CHECK(d.unsupported.empty());
    }
    {  // the kick family has an undisputed clip on the guitar track, and a
       // keyboard clip shares its start with a kick clip: the family the
       // track is named for still wins at the shared start
        PtxDocument d = session();
        d.sources.push_back({"Guit_51 L.wav", "Guit_51 L.wav", 100000});  // 6
        d.sources.push_back({"Teclado 1_11.L.wav", "t.wav", 100000});     // 7
        d.tracks.push_back(track("Guit L", {at(2, 100, "BMB_20"), at(6, 0, "Guit_51 L"),
                                            at(2, 800, "BMB_20"), at(6, 800, "Guit_51 L")}));
        d.tracks.push_back(
            track("Teclado 1.dup1.L", {at(2, 50, "BMB_20"), at(7, 50, "Teclado 1_11")}));
        drop_decoder_artefacts(d);
        CHECK(d.tracks[4].regions.size() == 3);
        CHECK(d.tracks[4].regions.back().name == "Guit_51 L");
        CHECK(d.tracks[5].regions.size() == 1);
        CHECK(!d.tracks[5].regions.empty() && d.tracks[5].regions[0].name == "Teclado 1_11");
    }
    {  // a kick clip butted to the end of the guitar's own clip goes; a second
       // one goes too only while no other kick clip stands on its own there
        PtxDocument d = session();
        d.sources.push_back({"Guit_51 L.wav", "Guit_51 L.wav", 100000});  // 6
        d.tracks.push_back(track("Guit L", {at(6, 0, "Guit_51 L"), at(2, 1000, "BMB_31")}));
        d.tracks.push_back(track("Guit R", {at(6, 0, "Guit_13 R"), at(2, 1000, "BMB_a"),
                                            at(2, 5000, "BMB_b")}));
        drop_decoder_artefacts(d);
        CHECK(d.tracks[4].regions.size() == 1);
        CHECK(d.tracks[5].regions.size() == 3);  // the kick family is the track's choice
    }
    if (fails) return 1;
    std::printf("ptx artefacts: ok\n");
    return 0;
}

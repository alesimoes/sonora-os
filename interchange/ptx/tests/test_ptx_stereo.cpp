// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>

#include "../src/ptx_map.h"
#include "../src/ptx_stereo.h"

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

PtxRegion region(std::uint32_t source, std::uint64_t start, const std::string& name) {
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

PtxDocument doc_with_sources(std::initializer_list<const char*> files) {
    PtxDocument d;
    d.sample_rate = 44100;
    for (const char* f : files) d.sources.push_back({f, f, 100000});
    return d;
}

}  // namespace

int main() {
    {  // two channels with one name: one stereo track, region pairs by file
        PtxDocument d = doc_with_sources({"OV.L.wav", "OV.R.wav", "solo.wav"});
        d.tracks.push_back(track("OVERS", {region(0, 0, "OV-01.L"), region(0, 5000, "OV-02.L")}));
        d.tracks.push_back(track("OVERS", {region(1, 0, "OV-01.R"), region(1, 5000, "OV-02.R")}));
        d.tracks.push_back(track("Solo", {region(2, 0, "solo")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 2);
        CHECK(d.tracks[0].name == "OVERS" && d.tracks[0].channels == 2);
        CHECK(d.tracks[0].regions.size() == 2);
        CHECK(d.tracks[0].regions[0].source_index == 0);
        CHECK(d.tracks[0].regions[0].right_source_index == 1);
        CHECK(d.tracks[0].regions[0].name == "OV-01");
        CHECK(d.tracks[1].channels == 1 && d.tracks[1].name == "Solo");
        pair_stereo_tracks(d);  // idempotent
        CHECK(d.tracks.size() == 2);
    }
    {  // one mono file on both channels (a stereo track of a mono guide)
        PtxDocument d = doc_with_sources({"guia.wav"});
        d.tracks.push_back(track("guia", {region(0, 10, "guia-01.L")}));
        d.tracks.push_back(track("guia", {region(0, 10, "guia-01.R")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 1 && d.tracks[0].regions.size() == 1);
        CHECK(d.tracks[0].regions[0].right_source_index == 0);
    }
    {  // X.L / X.R tracks fold when their clips share files
        PtxDocument d = doc_with_sources({"T_18.L.wav", "T_18.R.wav"});
        d.tracks.push_back(track("Teclado2.dup1.L", {region(0, 0, "T_18.L")}));
        d.tracks.push_back(track("Teclado2.dup1.R", {region(1, 0, "T_18.R")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 1 && d.tracks[0].name == "Teclado2.dup1");
        CHECK(d.tracks[0].regions[0].right_source_index == 1);
    }
    {  // .L / .R names with unrelated clips stay two tracks
        PtxDocument d = doc_with_sources({"a.wav", "b.wav"});
        d.tracks.push_back(track("X.L", {region(0, 0, "a")}));
        d.tracks.push_back(track("Y.R", {region(1, 0, "b")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 2);
    }
    {  // distinct names are never folded; order is kept
        PtxDocument d = doc_with_sources({"a.wav"});
        d.tracks.push_back(track("Guit L", {region(0, 0, "a")}));
        d.tracks.push_back(track("Guit L 2", {region(0, 0, "a")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 2 && d.tracks[0].name == "Guit L");
    }
    {  // a clip with no partner plays on both sides and is reported
        PtxDocument d = doc_with_sources({"a.L.wav", "a.R.wav", "x.wav"});
        d.tracks.push_back(track("S", {region(0, 0, "a.L"), region(2, 9000, "x")}));
        d.tracks.push_back(track("S", {region(1, 0, "a.R")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks[0].regions.size() == 2);
        CHECK(d.tracks[0].regions[1].right_source_index == 2);
        CHECK(d.approximated.size() == 2);
    }
    {  // mapped: a 2-channel track, two sources per region, region names kept
        PtxDocument d = doc_with_sources({"OV.L.wav", "OV.R.wav"});
        d.tracks.push_back(track("OVERS", {region(0, 0, "take A.L")}));
        d.tracks.push_back(track("OVERS", {region(1, 0, "take A.R")}));
        pair_stereo_tracks(d);
        sonora::model::Snapshot s;
        ConversionReport rep;
        std::string err;
        CHECK(map_ptx_document(d, 0, s, rep, err));
        CHECK(s.edit->tracks.size() == 1);
        CHECK(s.edit->tracks[0]->channels == 2);
        const auto& reg = s.edit->tracks[0]->playlists[0]->regions[0];
        CHECK(reg.channels.size() == 2 && reg.channels[0].source != reg.channels[1].source);
        CHECK(reg.name == "take A");
        CHECK(!rep.approximated.empty());
    }
    {  // any L/R marker folds when the clips line up, edges a few samples apart
        PtxDocument d = doc_with_sources({"g1.wav", "g2.wav", "k1.wav", "k2.wav", "x1.wav", "x2.wav"});
        PtxRegion r2 = region(1, 5, "g2");
        r2.length_samples = 1006;  // 6 samples longer, source offset moved with it
        r2.offset_samples = 5;
        d.tracks.push_back(track("Guit L", {region(0, 0, "g1")}));
        d.tracks.push_back(track("Guit R", {r2}));
        d.tracks.push_back(track("Teclado distL.L", {region(2, 0, "k1")}));
        d.tracks.push_back(track("Teclado Disto R.R", {region(3, 0, "k2")}));
        d.tracks.push_back(track("XL", {region(4, 0, "x1")}));
        d.tracks.push_back(track("XR", {region(5, 0, "x2")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 3);
        CHECK(d.tracks[0].name == "Guit" && d.tracks[0].regions[0].right_source_index == 1);
        CHECK(d.tracks[1].channels == 2 && d.tracks[2].name == "X");
    }
    {  // edges further apart than the tolerance do not fold
        PtxDocument d = doc_with_sources({"g1.wav", "g2.wav"});
        PtxRegion far = region(1, 100, "g2");
        d.tracks.push_back(track("Guit L", {region(0, 0, "g1")}));
        d.tracks.push_back(track("Guit R", {far}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 2);
    }
    {  // a track between the two sides
        PtxDocument d = doc_with_sources({"a.wav", "b.wav", "k.wav"});
        d.tracks.push_back(track("Over L", {region(0, 0, "a")}));
        d.tracks.push_back(track("Kick", {region(2, 0, "k")}));
        d.tracks.push_back(track("Over R", {region(1, 0, "b")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 2);
        CHECK(d.tracks[0].name == "Over" && d.tracks[0].channels == 2);
        CHECK(d.tracks[0].regions[0].right_source_index == 1);
        CHECK(d.tracks[1].name == "Kick" && d.tracks[1].channels == 1);
    }
    {  // the right side listed first
        PtxDocument d = doc_with_sources({"a.wav", "b.wav"});
        d.tracks.push_back(track("Teclado R", {region(1, 0, "b")}));
        d.tracks.push_back(track("Teclado L", {region(0, 0, "a")}));
        pair_stereo_tracks(d);
        CHECK(d.tracks.size() == 1 && d.tracks[0].name == "Teclado");
        CHECK(d.tracks[0].regions[0].source_index == 0);
        CHECK(d.tracks[0].regions[0].right_source_index == 1);
    }
    return fails == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Regression: libptformat listed crossfade entries as clips from other
// tracks, each on the start sample of a real clip; the import must say so.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/ptx_overlap.h"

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

PtxRegion at(std::uint32_t source, std::uint64_t start) {
    PtxRegion r;
    r.source_index = source;
    r.start_samples = start;
    r.length_samples = 1000;
    return r;
}

PtxTrack track(const std::string& name, std::vector<PtxRegion> regions) {
    PtxTrack t;
    t.name = name;
    t.regions = std::move(regions);
    return t;
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

}  // namespace

int main() {
    {  // a bass track carrying a kick clip on a real clip's start
        PtxDocument d;
        d.tracks.push_back(track("BaixoM", {at(0, 0), at(1, 4730412), at(2, 4730412), at(0, 9000)}));
        d.tracks.push_back(track("BMB", {at(2, 0), at(2, 5000)}));
        d.tracks.push_back(track("CX", {at(3, 10), at(4, 10), at(5, 10)}));
        flag_same_start_clips(d);
        CHECK(d.approximated.size() == 1);
        const std::string line = d.approximated.empty() ? std::string() : d.approximated[0];
        CHECK(has(line, "5 clips"));
        CHECK(has(line, "'BaixoM' (2)"));
        CHECK(has(line, "'CX' (3)"));
        CHECK(!has(line, "'BMB'"));
        CHECK(has(line, "AAF"));
        CHECK(d.tracks[0].regions.size() == 4);  // nothing removed
        CHECK(d.tracks[2].regions.size() == 3);
    }
    {  // clean session: no line
        PtxDocument d;
        d.tracks.push_back(track("Kick", {at(0, 0), at(0, 1000), at(0, 2000)}));
        flag_same_start_clips(d);
        CHECK(d.approximated.empty());
    }
    if (fails) return 1;
    std::printf("ptx overlap: ok\n");
    return 0;
}

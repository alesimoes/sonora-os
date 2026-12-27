// SPDX-License-Identifier: GPL-3.0-or-later
//
// A session file whose crossfades are not in the order of their regions (a
// script wrote it) opens with the list sorted and one repair that says so,
// instead of refusing the whole session. What sorting cannot mend is still
// refused.
#include <string>

#include "model_test.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

// The object starting at or before `inside`, as [from, to).
bool object_around(const std::string& text, std::size_t inside, std::size_t& from, std::size_t& to) {
    if (inside == std::string::npos) return false;
    from = text.rfind('{', inside);
    to = text.find('}', inside);
    if (from == std::string::npos || to == std::string::npos) return false;
    ++to;
    return true;
}

// Three butting regions with a crossfade at each join, saved.
int two_crossfades(std::string& bytes) {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddTrack t = add_track(ids, "Vox");
    CHECK_APPLY(h, t);
    const AddSource src = add_source(ids, 1'000'000, 1, t.track);
    CHECK_APPLY(h, src);
    const Id a = ids(), b = ids(), c = ids();
    CHECK_APPLY(h, (PlaceRegion{t.playlist, region(a, src.source.id, 100000, 100000, 200000)}));
    CHECK_APPLY(h, (PlaceRegion{t.playlist, region(b, src.source.id, 200000, 100000, 500000)}));
    CHECK_APPLY(h, (PlaceRegion{t.playlist, region(c, src.source.id, 300000, 100000, 700000)}));
    CHECK_APPLY(h, (SetCrossfade{t.playlist, Crossfade{a, b, 960, Align::Centre, FadeShape::EqualPower}}));
    CHECK_APPLY(h, (SetCrossfade{t.playlist, Crossfade{b, c, 480, Align::Centre, FadeShape::EqualPower}}));
    std::string error;
    CHECK(serialize(h.current(), WriteInfo{"script", 3}, bytes, error));
    return 0;
}

int an_unsorted_list_opens_sorted_and_says_so() {
    std::string bytes;
    CHECK(two_crossfades(bytes) == 0);
    std::size_t a0 = 0, a1 = 0, b0 = 0, b1 = 0;
    const std::size_t left = bytes.find("\"left\":");
    CHECK(object_around(bytes, left, a0, a1));
    CHECK(object_around(bytes, bytes.find("\"left\":", a1), b0, b1));
    const std::string swapped = bytes.substr(0, a0) + bytes.substr(b0, b1 - b0) +
                                bytes.substr(a1, b0 - a1) + bytes.substr(a0, a1 - a0) +
                                bytes.substr(b1);
    CHECK(swapped != bytes && swapped.size() == bytes.size());

    Loaded l;
    LoadError e;
    if (!deserialize(swapped, l, e)) std::fprintf(stderr, "  %s\n", e.text().c_str());
    CHECK(deserialize(swapped, l, e));
    CHECK(l.repairs.size() == 1);
    CHECK(l.repairs[0].path == "tracks[0].playlists[0].crossfades");
    CHECK(mentions(l.repairs[0].was, "out of order"));
    CHECK(invariants_hold(l.snapshot));
    // Saved again, it is the file it should have been.
    std::string again, error;
    CHECK(serialize(l.snapshot, WriteInfo{l.written_by, l.save_generation}, again, error));
    CHECK(again == bytes);

    // In order: nothing to report.
    CHECK(deserialize(bytes, l, e));
    CHECK(l.repairs.empty());

    // The same crossfade twice is no order problem.
    const std::string twice = bytes.substr(0, a0) + bytes.substr(b0, b1 - b0) +
                              bytes.substr(a1, b0 - a1) + bytes.substr(b0, b1 - b0) +
                              bytes.substr(b1);
    CHECK(!deserialize(twice, l, e));
    CHECK(mentions(e.text(), "a second crossfade"));
    return 0;
}

}  // namespace

int main() {
    if (an_unsorted_list_opens_sorted_and_says_so() != 0) return 1;
    std::printf("model_crossfade_order: ok\n");
    return 0;
}

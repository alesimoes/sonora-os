// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track heights kept across runs (ADR-0106, TrackViews): per machine, by
// session id, in the track views file and never in the session. The new
// presets and a height of the row's own come back as they were written; a
// file of an older build (no "scale") reads as its presets; a row back at
// medium leaves no entry; one session's heights never show in another.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "track_row_geometry.h"
#include "track_views.h"

using namespace sonora::ui;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

static std::string temp_file(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "sonora-track-height-test";
    std::filesystem::create_directories(dir);
    const auto path = dir / name;
    std::filesystem::remove(path);
    return path.string();
}

static std::string slurp(const std::string& path) {
    std::stringstream s;
    s << std::ifstream(path).rdbuf();
    return s.str();
}

static int round_trip() {
    const std::string path = temp_file("heights.json");
    {
        TrackViews a(path);
        a.set("s1", 1, {TrackHeight::Mini, false});
        a.set("s1", 2, {TrackHeight::Extreme, false});
        TrackView own;
        own.height = TrackHeight::Large;
        own.scale = 1.9;
        a.set("s1", 3, own);
        a.set("s2", 1, {TrackHeight::Jumbo, false});
        CHECK(a.save_error().empty());
    }
    TrackViews b(path);
    std::string why;
    CHECK(b.load(why) && why.empty());
    CHECK(b.get("s1", 1).height == TrackHeight::Mini && b.get("s1", 2).height == TrackHeight::Extreme);
    CHECK(b.get("s1", 3).height == TrackHeight::Large && b.get("s1", 3).scale > 1.89 && b.get("s1", 3).scale < 1.91);
    CHECK(row_scale(b.get("s1", 3)) > 1.89);
    // Per session: the other session has its own, a third has none.
    CHECK(b.get("s2", 1).height == TrackHeight::Jumbo && b.get("s2", 2).height == TrackHeight::Medium);
    CHECK(b.get("s3", 1).height == TrackHeight::Medium && !(b.get("s3", 1).scale > 0.0));

    // A row with only a height of its own is not plain: it is kept.
    TrackView only_scale;
    only_scale.scale = 1.2;
    b.set("s4", 9, only_scale);
    CHECK(b.customised("s4") == 1);
    // Back at medium, with no height of its own, it leaves no entry behind.
    b.set("s4", 9, {});
    CHECK(b.customised("s4") == 0);
    CHECK(slurp(path).find("\"s4\"") == std::string::npos);
    // A preset writes no "scale"; a dragged height does.
    const std::string text = slurp(path);
    CHECK(text.find("\"scale\"") != std::string::npos);
    CHECK(text.find("\"mini\"") != std::string::npos && text.find("\"extreme\"") != std::string::npos);
    return 0;
}

static int older_and_odd_files() {
    // A file of a build before the drag: presets only, no "scale".
    const std::string old = temp_file("old.json");
    std::ofstream(old) << R"({"version":1,"sessions":{"s":{"1":{"height":"jumbo","hidden":false},)"
                          R"("2":{"height":"small","hidden":true}}}})";
    TrackViews a(old);
    std::string why;
    CHECK(a.load(why));
    CHECK(a.get("s", 1).height == TrackHeight::Jumbo && !(a.get("s", 1).scale > 0.0));
    CHECK(a.get("s", 2).height == TrackHeight::Small && a.get("s", 2).hidden);

    // A scale that is not a positive number is no height of its own; one
    // outside the limits is held to them when the row is sized.
    const std::string odd = temp_file("odd.json");
    std::ofstream(odd) << R"({"version":1,"sessions":{"s":{"1":{"height":"large","hidden":false,"scale":-3},)"
                          R"("2":{"height":"large","hidden":false,"scale":"tall"},)"
                          R"("3":{"height":"medium","hidden":false,"scale":900}}}})";
    TrackViews b(odd);
    CHECK(b.load(why));
    CHECK(!(b.get("s", 1).scale > 0.0) && !(b.get("s", 2).scale > 0.0));
    CHECK(row_scale(b.get("s", 1)) == height_scale(TrackHeight::Large));
    CHECK(row_scale(b.get("s", 3)) == kMaxRowScale);
    return 0;
}

int main() {
    if (round_trip() || older_and_odd_files()) return 1;
    std::printf("track height persistence: ok\n");
    return 0;
}

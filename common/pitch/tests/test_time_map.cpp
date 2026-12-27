// SPDX-License-Identifier: GPL-3.0-or-later
// Where moved notes are heard (ADR-0398): held notes stay, the consonant
// before a note moves with it, and nothing folds or leaves a hole.
#include <cmath>
#include <string>

#include "sonora/pitch/time_map.h"
#include "synth.h"

using namespace sonora;
using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;

api::TuneNote note(uint64_t start, uint64_t end, int32_t move_start = 0, int32_t move_end = 0) {
    api::TuneNote n;
    n.start = start;
    n.end = end;
    n.move_start = move_start;
    n.move_end = move_end;
    return n;
}

int test_unmoved_is_empty() {
    TimeMap map;
    std::string why;
    CHECK(time_map({{note(1000, 2000)}}, kRate, 48000, 0, 48000, map, why));
    CHECK(map.anchors().empty() && map.identity());
    CHECK(map.sung_at(1234.5) == 1234.5 && map.heard_at(7.0) == 7.0 && map.rigid_at(5.0));
    return 0;
}

int test_a_moved_note_between_held_ones() {
    // The middle note 50 ms late; its neighbours are listed, so they hold.
    const api::TuneSpec spec{{note(10000, 30000), note(50000, 70000, 2400, 2400), note(90000, 110000)}};
    TimeMap map;
    std::string why;
    CHECK(time_map(spec, kRate, 144000, 0, 144000, map, why));
    CHECK(!map.identity());
    for (const double at : {0.0, 10000.0, 20000.0, 30000.0, 90000.0, 110000.0, 144000.0}) {
        CHECK(map.heard_at(at) == at && map.sung_at(at) == at);
    }
    CHECK(map.heard_at(50000.0) == 52400.0 && map.heard_at(60000.0) == 62400.0);
    CHECK(map.sung_at(72400.0) == 70000.0);
    // The 80 ms before it move too, unstretched; so do the 40 ms after.
    CHECK(map.heard_at(50000.0 - 3840.0) == 52400.0 - 3840.0 && map.rigid_at(52400.0 - 100.0));
    CHECK(map.heard_at(70000.0 + 1920.0) == 72400.0 + 1920.0);
    CHECK(!map.rigid_at(40000.0));
    for (std::size_t i = 1; i < map.anchors().size(); ++i) {
        CHECK(map.anchors()[i].sung > map.anchors()[i - 1].sung);
        CHECK(map.anchors()[i].heard > map.anchors()[i - 1].heard);
    }
    for (double at = 0.0; at < 144000.0; at += 777.0) {
        CHECK(std::fabs(map.sung_at(map.heard_at(at)) - at) < 1e-6);
    }
    return 0;
}

int test_handles_hold() {
    TimeMap map;
    std::string why;
    CHECK(time_map({{note(20000, 40000, -4800, 0)}}, kRate, 96000, 9600, 80000, map, why));
    CHECK(map.heard_at(5000.0) == 5000.0 && map.heard_at(9600.0) == 9600.0);
    CHECK(map.heard_at(90000.0) == 90000.0 && map.heard_at(20000.0) == 15200.0);
    return 0;
}

int test_refusals() {
    TimeMap map;
    std::string why;
    // No audio before the region to fill the hole.
    CHECK(!time_map({{note(0, 20000, 480, 0)}}, kRate, 96000, 0, 96000, map, why));
    CHECK(why.find("extend the region") != std::string::npos);
    CHECK(!time_map({{note(80000, 96000, 0, -480)}}, kRate, 96000, 0, 96000, map, why));
    CHECK(!time_map({{note(20000, 40000, -12000, 0)}}, kRate, 96000, 9600, 80000, map, why));
    CHECK(!time_map({{note(100, 200, 10, 10)}}, 0, 96000, 0, 96000, map, why));
    return 0;
}

int test_slice() {
    TimeMap map;
    std::string why;
    CHECK(time_map({{note(50000, 70000, 2400, 2400)}}, kRate, 144000, 0, 144000, map, why));
    const TimeMap part = map.slice({48000, 50400}, {72000, 74400});
    CHECK(part.anchors().front().heard == 0 && part.anchors().back().heard == 24000);
    CHECK(std::fabs(part.sung_at(2000.0) - 2000.0) < 1e-9);
    return 0;
}

}  // namespace

int main() {
    if (int r = test_unmoved_is_empty()) return r;
    if (int r = test_a_moved_note_between_held_ones()) return r;
    if (int r = test_handles_hold()) return r;
    if (int r = test_refusals()) return r;
    if (int r = test_slice()) return r;
    std::printf("pitch_time_map: ok\n");
    return 0;
}

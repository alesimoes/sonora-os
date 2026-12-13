// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the scene items did, counted for --measure and for the tests that
// say "nothing is rebuilt while idle" by events rather than by waiting.
// Counters only: nothing here changes what is drawn. The totals are atomics
// (the paint node is updated on the render thread); the per-class tallies
// are written on the GUI thread only, in updatePolish().
#pragma once

#include <atomic>
#include <cstdint>
#include <map>

namespace sonora::ui {

struct ClassRebuilds {
    uint64_t content = 0;
    uint64_t overlay = 0;
};

struct RenderCounters {
    std::atomic<uint64_t> polishes{0};
    std::atomic<uint64_t> content_rebuilds{0};
    std::atomic<uint64_t> overlay_rebuilds{0};
    // The drag layer (ADR-0364 §5): one lane, rebuilt on a pointer move.
    std::atomic<uint64_t> drag_lane_rebuilds{0};
    std::atomic<uint64_t> paint_updates{0};
    // ADR-0377 §1: what the rebuilds cost, in counts a test can bound.
    std::atomic<uint64_t> wave_rebuilds{0};    // builds that redrew the waveforms
    std::atomic<uint64_t> wave_columns{0};     // waveform columns computed
    std::atomic<uint64_t> peak_calls{0};       // PeakSource::peaks asks
    std::atomic<uint64_t> rects_uploaded{0};   // rectangles copied into vertices (6 each)
    std::atomic<uint64_t> text_nodes{0};       // text nodes created
    // Keyed by the item's class name literal (stable per metaobject).
    std::map<const char*, ClassRebuilds> by_class;  // GUI thread only
};

// One process-wide tally: a measurement hook, not state anything reads to
// decide behaviour.
inline RenderCounters& render_counters() {
    static RenderCounters c;
    return c;
}

}  // namespace sonora::ui

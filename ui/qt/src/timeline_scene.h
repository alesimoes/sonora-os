// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the timeline and the rulers show, as rectangles and labels in item
// coordinates, separated from how the scene graph draws them -- the same
// split as meter_model / MeterItem. No Qt: every pixel's colour can be
// tested by asking which rectangle covers it.
//
// Two layers, because they change at different rates. The content (lanes,
// grid, regions, waveforms, selection) changes when the operator edits,
// zooms or scrolls. The overlay (playhead, insertion cursor) moves 60 times
// a second while the transport rolls, and costs a handful of vertices.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "live_take.h"
#include "peak_source.h"
#include "time_format.h"

namespace sonora::ui {

struct SceneRect {
    float x = 0, y = 0, w = 0, h = 0;
    uint32_t argb = 0;  // straight alpha; the item premultiplies
};

struct SceneLabel {
    float x = 0, y = 0;  // top left
    float max_w = 0;     // elided to this width
    std::string text;
    uint32_t argb = 0;
    int px = 10;         // pixel size
};

inline bool operator==(const SceneLabel& a, const SceneLabel& b) {
    return a.x == b.x && a.y == b.y && a.max_w == b.max_w && a.argb == b.argb && a.px == b.px &&
           a.text == b.text;
}

// What one build did, for the render budget (ADR-0377 §1): counts, never
// times, so a test can bound them.
struct SceneStats {
    uint64_t wave_columns = 0;  // min/max columns computed
    uint64_t peak_calls = 0;    // PeakSource::peaks asks
};

// Three rectangle layers, drawn in this order, then the labels over them
// (ADR-0377 §1). `waves` holds the waveform columns and the sample curves:
// the costly part, which depends on the document, the view and a drag but
// never on the selection, so a click rebuilds `rects` and `top` and leaves
// it as it was. `rects` is what lies under a waveform (lanes, grid, region
// bodies), `top` what lies over it (fades, gain lines, outlines, ranges).
struct Scene {
    std::vector<SceneRect> rects;
    std::vector<SceneRect> waves;
    std::vector<SceneRect> top;
    std::vector<SceneLabel> labels;
    SceneStats stats;
    void clear() {
        clear_decor();
        waves.clear();
    }
    // Everything but the waves.
    void clear_decor() {
        rects.clear();
        top.clear();
        labels.clear();
        stats = {};
    }
    std::size_t rect_count() const { return rects.size() + waves.size() + top.size(); }
    // The three layers in drawing order, one list. For tests.
    std::vector<SceneRect> flat() const {
        std::vector<SceneRect> all(rects);
        all.insert(all.end(), waves.begin(), waves.end());
        all.insert(all.end(), top.begin(), top.end());
        return all;
    }
};

// The track lanes and everything on them, for a timeline of view.width x
// view.height. `drag` previews a gesture in progress. The take lanes of the
// tracks that show them (ADR-0049) are drawn under their rows, `lane_sel` the
// range selected on one. With `samples`, a clip on a track's row at
// kSampleViewMaxFpp or closer shows its samples instead of the overview,
// and a Pencil stroke in the hand is drawn on it (ADR-0096).
void build_timeline_scene(const model::Snapshot& s, const ViewState& view, const Selection& sel,
                          const Drag& drag, bool grid_lines, GridValue grid,
                          const PeakSource& peaks, Scene& out,
                          const EditController::LaneSelection& lane_sel = {},
                          const SampleSource* samples = nullptr,
                          // The lane a drag is editing is left out: it is drawn
                          // alone by build_drag_lane_scene (ADR-0364 §5).
                          bool hide_drag_lane = false,
                          // False: `out.waves` is kept as the last build left
                          // it and no peak is read (a selection change).
                          bool waves = true);

struct TransportOverlay {
    model::Frames playhead = 0;
    bool rolling = false;    // playing or recording: the playhead is drawn
    bool recording = false;  // and drawn in the record colour
};

// The insertion cursor while stopped, the playhead while rolling. Under it,
// `live`'s take as it is being recorded: on each recording track's lane a
// region in the record colour from where the take began to the playhead,
// its overview the track's input peaks. On the overlay, not the content,
// because it grows every tick, and over the lane's regions because the
// take is recording over them.
void build_timeline_overlay(const ViewState& view, const Selection& sel,
                            const TransportOverlay& t, std::vector<SceneRect>& out,
                            const LiveTake* live = nullptr);

// One ruler strip, `height` pixels tall, for the same view.
void build_ruler_scene(TimeFormat fmt, const model::SessionSettings& s, const ViewState& view,
                       double height, Scene& out);

// The marker ruler: each marker a flag at its frame with its name beside it,
// a selection marker's range a bar along the bottom, as the Edit window's
// Markers ruler shows Pro Tools' memory locations. EditController::marker_at
// is the hit test for the same geometry.
void build_marker_ruler_scene(const model::MarkerList& markers, const ViewState& view,
                              double height, Scene& out, model::Id picked = 0,
                              model::Frames picked_end = 0);

// Pro Tools' Tempo and Meter rulers (Logic's Tempo and Signature tracks),
// read from the session's tempo map: a mark at each change of that value
// with the value beside it, running to the next change. The value in force
// at the view's left edge is pinned there, so a view between changes still
// says what it is in. Read as tempo_index_at() reads the map: an entry out
// of order is not a change, and one that repeats the value is not drawn.
// Track: the tempo track under both, the map as a stepped line (ADR-0050).
enum class ConductorRuler { Tempo, Meter, Track };
void build_conductor_ruler_scene(ConductorRuler kind, const model::SessionSettings& s,
                                 const ViewState& view, double height, Scene& out);

// The topmost rectangle containing (x, y), or nullptr. For tests.
const SceneRect* rect_at(const std::vector<SceneRect>& rects, float x, float y);
// The same over a scene's three layers, top first.
const SceneRect* rect_at(const Scene& scene, float x, float y);

}  // namespace sonora::ui

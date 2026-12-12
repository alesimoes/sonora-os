// SPDX-License-Identifier: GPL-3.0-or-later
//
// Why a scene item must redraw (ADR-0377 §2). SessionModel::sync says what
// changed as a mask of these bits; each item says which bits its layers are
// drawn from, and rebuilds only those. A click changes the selection, which
// the rulers never draw and the waveforms never depend on, so it rebuilds
// neither. A bit missing from an item's mask is a stale screen: every mask
// has a test (test_render_budget.cpp).
#pragma once

namespace sonora::ui {

enum DirtyBit : unsigned {
    kDirtyView = 1u << 0,       // zoom, scroll, size, row heights, device pixel ratio
    kDirtyDocument = 1u << 1,   // a new document revision
    kDirtySelection = 1u << 2,  // the edit selection or the insertion point
    kDirtyDrag = 1u << 3,       // a gesture in the hand (not a one-lane drag)
    kDirtyEdit = 1u << 4,       // edit mode or grid value: the grid lines
    kDirtyLane = 1u << 5,       // the range selected on a take lane
    kDirtyPeaks = 1u << 6,      // an overview or a sample window arrived
    kDirtyGesture = 1u << 7,    // a press or release before the pointer moved
    kDirtyAll = 0xffffu,
};

// What the timeline's waveform layer is drawn from: no selection, no grid.
inline constexpr unsigned kTimelineWaveDeps = kDirtyView | kDirtyDocument | kDirtyDrag | kDirtyPeaks;
// What a ruler is drawn from: the view and the session's maps and markers.
inline constexpr unsigned kRulerDeps = kDirtyView | kDirtyDocument;

}  // namespace sonora::ui

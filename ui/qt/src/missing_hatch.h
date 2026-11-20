// SPDX-License-Identifier: GPL-3.0-or-later
//
// A clip whose audio file is missing (ADR-0301) plays silence, and the Edit
// window must not draw it like one that sounds: stripes over its body and a
// line through its name. Rectangles only, as the rest of the scene, so a test
// asks which rectangle covers a pixel.
#pragma once

#include <set>

#include "timeline_scene.h"

namespace sonora::ui {

// Whether any channel of `r` reads a source in `missing`.
bool region_is_missing(const model::Region& r, const std::set<model::Id>* missing);

// The stripes over [cx0, cx1) x [y, y + h) and, when `name_w` > 0, the
// strike-through over the first `name_w` pixels of the name band.
void draw_missing_hatch(double cx0, double cx1, double y, double h, double band, double name_w,
                        Scene& out);

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// A declick at the hard edges of a playlist (ADR-0386): an edge inside a file,
// with no fade and no crossfade of the operator's, steps from silence or from
// other audio, which is heard as a click. The plan builder and consolidate
// use the same rule, so a rendered range sounds as it played. The document
// is never changed. Control thread or a worker; never the audio thread.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/fade_curve.h"
#include "sonora/model/model.h"

namespace sonora {

// One playing region as its segment has it: the operator's fades and
// crossfades applied, muted regions left out.
struct DeclickClip {
    int64_t start = 0;
    int64_t end = 0;
    int64_t source_offset = 0;
    int64_t fade_in_end = 0;      // == start: no fade in
    int64_t fade_out_start = 0;   // == end: no fade out
    FadeCurve fade_in_shape = FadeCurve::Linear;
    FadeCurve fade_out_shape = FadeCurve::Linear;
    const model::Region* region = nullptr;   // its source channels
    int64_t source_frames = 0;               // the shortest of its sources
    bool recorded = false;                   // a take, whose file starts mid-sound
};

// `clips` are one track's, sorted by start, over sources in `sources`. For
// each edge without a fade:
//  - two clips that continue the same source sample to sample: untouched;
//  - two clips that meet: a crossfade of up to `frames` in the audio the file
//    holds before the cut (so an attack at the cut stays whole), or else
//    after it;
//  - next to silence: a fade of `frames` inside the clip, unless the edge is
//    the start or end of an imported file, which is not a cut.
// Never more than half a clip. `frames` 0 changes nothing.
void declick_edges(std::vector<DeclickClip>& clips, int64_t frames);

// Fills region, source_frames and recorded from the pool.
void set_declick_source(const model::Snapshot& snapshot, const model::Region& region,
                        DeclickClip& clip);

}  // namespace sonora

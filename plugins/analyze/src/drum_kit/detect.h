// SPDX-License-Identifier: GPL-3.0-or-later
//
// Kick and snare hits of a whole song, or every hit of one drum's own track (the
// only way to toms: the detector has no class for them), for extraction (plan
// dsp.drum_trigger §5.1). Onsets and first classes come from AS Drum Match's detector
// (drum/drum_hits.h, which this does not change); on top of it: the song in
// chunks, a second kick that close to the first is kept when the click really
// rises again, and each hit is compared with its class so that bleed and wrong
// classes are thrown out. Offline only; allocates.
#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

#include "sonora/drumkit/hit_doc.h"

namespace sonora::analyze::drumkit_extract {

struct Found {
    drumkit::Drum drum = drumkit::Drum::Kick;
    std::size_t onset = 0;  // 48 kHz frames
    std::size_t next = 0;   // the next drum or cymbal onset, or the end
    std::size_t prev = 0;   // the previous one; `onset` when there is none
    float peak_db = 0.0f;
    float likeness = 1.0f;  // 0..1 against the median of its class
};

// In time order. `kind` one drum's: every hit that is not a cymbal is that drum.
std::vector<Found> detect_hits(const std::vector<float>& mono48, drumkit::SourceKind kind,
                               const std::atomic<bool>* cancel = nullptr);

}  // namespace sonora::analyze::drumkit_extract

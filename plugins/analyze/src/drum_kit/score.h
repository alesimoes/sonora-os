// SPDX-License-Identifier: GPL-3.0-or-later
//
// How good one hit is as a sample, 0 to 100 (plan §5.1 step 2): how long it is
// alone, what was still ringing before it, how much the separator had to take
// off it, cymbals in its tail, clipping, likeness to its class, and punch and
// body against the other hits of its drum (a clean but thin snare is not the
// one to keep). The thresholds are first guesses, to be set by ear on real
// songs. Offline only; allocates.
#pragma once

#include <cstddef>
#include <vector>

#include "detect.h"
#include "kit_audio.h"
#include "sonora/drumkit/hit_doc.h"

namespace sonora::analyze::drumkit_extract {

struct Measured {
    drumkit::HitMeasures m;
    float punch_db = 0.0f;  // first 10 ms peak over the first 100 ms RMS
    float body_db = 0.0f;   // body band against the whole, first 100 ms
    bool overlapped = false;
};

struct Score {
    float score = 0.0f;
    drumkit::Verdict verdict = drumkit::Verdict::Poor;
    std::vector<drumkit::Reason> reasons;
};

// `signal` is what the hit is cut from; `mix` the song it was separated from,
// or null. Both at the same timeline.
Measured measure_hit_cleanliness(const Audio& signal, const Audio* mix, const Found& hit);

// One drum's hits together: punch and body are judged against their median.
// `from_mix`: cut from a full mix with no separator, never Good.
std::vector<Score> score_hits(const std::vector<Measured>& hits, drumkit::Drum drum, bool from_mix);

}  // namespace sonora::analyze::drumkit_extract

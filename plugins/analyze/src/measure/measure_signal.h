// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio a measurement reads, cut into its sections (plan
// finisher.role_rack, A1). One planar L/R pair per section: a mono source is
// copied to both channels, so correlation reads 1 and side/mid reads "no
// side" without a special case further down.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/measure.h"

namespace sonora::analyze::measure::detail {

struct Segment {
    std::vector<float> l, r;
};

struct PreparedSignal {
    int sample_rate = 0;
    int channels = 2;   // of the source; the loudness meter reads a mono file as one channel (BS.1770)
    std::vector<Segment> segments;
    std::vector<SectionRecord> records;   // what the report's `sections` holds
};

// Refuses: no audio, more than two channels, a rate outside 8-384 kHz, a
// non-finite sample, or a section the contract's record_section refuses.
// Empty request sections mean the whole signal as one section.
bool prepare_signal(const MeasureRequest& request, PreparedSignal& out, std::string& error);

}  // namespace sonora::analyze::measure::detail

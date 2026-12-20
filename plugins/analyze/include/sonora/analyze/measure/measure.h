// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measurement API (plan finisher.role_rack, 11b layer 1). Callers take
// a Measurer by reference, so the rack's Learn, the Mix Assistant and the
// agent tools test against the fake (measure_fakes.h) and A1 supplies the
// real one. It reads audio, allocates and is never called on an audio
// thread.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/measure_report.h"

namespace sonora::analyze::measure {

// Interleaved audio the caller already has (a live capture, a clip read
// offline). The measurer never opens a file of its own choosing.
struct AudioView {
    const float* samples = nullptr;
    int channels = 0;
    long long frames = 0;
    int sample_rate = 0;
};

struct MeasureRequest {
    std::string source;              // label copied into the report
    AudioView audio;
    // Empty = the whole signal, recorded as one section [0, length]. A
    // negative or inverted window is refused (record_section), never
    // read as "to the end".
    std::vector<Section> sections;
};

class Measurer {
public:
    virtual ~Measurer() = default;

    // kind = Measure; gain_db is 0 in every band.
    virtual bool measure(const MeasureRequest& request, MeasureReport& out,
                         std::string& error) = 0;

    // kind = Compare: B against A at matched gain; gain_db per band is
    // what moves B towards A.
    virtual bool compare(const MeasureRequest& a, const MeasureRequest& b,
                         MeasureReport& out, std::string& error) = 0;
};

}  // namespace sonora::analyze::measure

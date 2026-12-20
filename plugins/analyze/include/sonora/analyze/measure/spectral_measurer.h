// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real Measurer (plan finisher.role_rack, A1) behind `sonora-analyze
// measure` and `compare`. It reads audio the caller already holds (a clip
// decoded offline, a live capture), through common/dsp's BS.1770 meter and
// a Welch spectrum on the report's 1/6-octave grid, and allocates: never on
// an audio thread.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/measure.h"

namespace sonora::analyze::measure {

// The outcome of judging B against A with the report's tolerances. Each
// failure names the quantity, the measured distance and its tolerance.
struct CompareVerdict {
    bool pass = true;
    std::vector<std::string> failures;
};

class SpectralMeasurer final : public Measurer {
public:
    bool measure(const MeasureRequest& request, MeasureReport& out,
                 std::string& error) override;

    // Both signals are measured over their own sections and normalised by
    // their integrated LUFS (matched gain). The report is B's: its bands
    // carry B's level, A's as target and A minus B as gain (never a boost
    // in a band B leaves empty); tone is B minus A at equal power.
    // Emptiness (cut_here) of the tone bands, the gain clamp and the verdict
    // all follow the reference A: a band is scored where A has energy, from
    // the levels (not from the schema-clamped gain), so a B high-passed under
    // an A with lows fails there. Every section must hold 16384 frames.
    bool compare(const MeasureRequest& a, const MeasureRequest& b, MeasureReport& out,
                 std::string& error) override;

    // The same, plus the verdict. A and B must share a sample rate.
    bool compare_judged(const MeasureRequest& a, const MeasureRequest& b, MeasureReport& out,
                        CompareVerdict& verdict, std::string& error);
};

}  // namespace sonora::analyze::measure

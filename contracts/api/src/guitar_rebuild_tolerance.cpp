// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0379 §5: whether a proposal's prediction lands within tolerance. The
// analyser's closed loop stops on this; the window shows it as the verdict
// (it never disables Apply, owner 2026-12-15).
#include <cmath>
#include <cstdio>

#include "sonora/api/guitar_rebuild.h"

namespace sonora::api {

namespace {

bool miss(std::string& why, const char* what, double db, double hz) {
    char text[96];
    std::snprintf(text, sizeof text, "%s %+.1f dB at %.0f Hz", what, db, hz);
    why = text;
    return false;
}

}  // namespace

bool rebuild_within_tolerance(const RebuildProposal& p, std::string& why) {
    const RebuildPrediction& r = p.predicted;
    RebuildCurve residual;
    if (!rebuild_curve_residual(p.target.curve, r.measure.curve, residual))
        return why = "the target and predicted curves are not on one grid", false;
    for (std::size_t i = 0; i < residual.db.size(); ++i) {
        const double hz = rebuild_curve_hz(residual.points_per_octave, i);
        const double d = residual.db[i];
        if (hz >= 150.0 && hz <= 5000.0 && std::fabs(d) > p.tolerance_db)
            return miss(why, "fine residual", d, hz);
        // Fizz is a ceiling: any distance under the target, at most the
        // tolerance over it.
        if (hz > kRebuildFizzLowHz && hz <= kRebuildFizzHighHz && -d > p.tolerance_db)
            return miss(why, "fizz over target", -d, hz);
    }
    if (r.measure.mud_index_db > p.target.mud_index_db + 1.0)
        return why = "mud index more than 1 dB over the reference", false;
    if (r.measure.harsh_index_db > p.target.harsh_index_db + 1.0)
        return why = "harsh index more than 1 dB over the reference", false;
    if (std::fabs(r.loudness_delta_lu) > 0.5) return why = "loudness moved more than 0.5 LU", false;
    if (r.low_mono_correlation < 0.8) return why = "mono correlation below 300 Hz under 0.8", false;
    return true;
}

}  // namespace sonora::api

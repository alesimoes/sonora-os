// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's fine curves (ADR-0379 §5): level in dB on a fixed
// log-frequency grid from 80 Hz to 10 kHz at 96 to 288 points per octave
// (1/96 octave or finer, owner 2026-12-15). The analyser writes one per
// measure (current, target, predicted) and, when it proposes one, the
// matching-filter curve; the window overlays them and the residual.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace sonora::api {

inline constexpr double kRebuildCurveLowHz = 80.0;
inline constexpr double kRebuildCurveHighHz = 10000.0;
inline constexpr double kMinRebuildCurvePointsPerOctave = 96.0;
inline constexpr double kMaxRebuildCurvePointsPerOctave = 288.0;
// log2(10000/80) * 288 + 1 = 2007, rounded up.
inline constexpr std::size_t kMaxRebuildCurvePoints = 2048;
// Every point within +/- this, relative to the signal's integrated loudness.
inline constexpr double kMaxRebuildCurveDb = 60.0;

// Point i is at kRebuildCurveLowHz * 2^(i / points_per_octave); the count is
// rebuild_curve_points(points_per_octave), so the last point is at or just
// under 10 kHz. An empty `db` means "no curve" (only allowed where a field
// says so).
struct RebuildCurve {
    double points_per_octave = kMinRebuildCurvePointsPerOctave;
    std::vector<double> db;

    bool operator==(const RebuildCurve& o) const {
        return points_per_octave == o.points_per_octave && db == o.db;
    }
};

// floor(log2(high/low) * ppo) + 1; 0 when ppo is outside 96..288.
std::size_t rebuild_curve_points(double points_per_octave);
double rebuild_curve_hz(double points_per_octave, std::size_t i);

// Shape and range: ppo in range, db.size() == rebuild_curve_points(ppo) (or
// empty when allow_empty), every point finite and within kMaxRebuildCurveDb.
bool validate_rebuild_curve(const RebuildCurve& c, bool allow_empty, const char* where,
                            std::string& why);

// target - predicted, point by point; false when the grids differ or either
// is empty. Positive = the result is still under the target there.
bool rebuild_curve_residual(const RebuildCurve& target, const RebuildCurve& predicted,
                            RebuildCurve& out);

}  // namespace sonora::api

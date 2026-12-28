// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sound field at the microphone (cab_model.h, steps 3 and 4), apart from
// every published curve: geometry, the cone as rings, the other sources and
// the microphone's pattern. A value of 1 at every frequency would be the miked
// speaker far away on its axis, heard by the microphone at the distance its
// curve was published at.
//
// Proximity: the gradient term is summed over the whole cone, each element at
// its own distance and angle, not taken from one point. A point source close
// to the grille would give some 30 dB at 100 Hz, far over the 6 to 10 dB the
// makers state; a cone has a finite ratio of velocity to pressure right up to
// its surface (Beranek and Mellow 2012, ch. 13, the piston's near field), so
// the boost stays bounded with no floor put on the distance.
//
// Allocates nothing; no member outlives the object.
#pragma once

#include <complex>

#include "cab_model.h"

namespace sonora::native::cab {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct MicPlacement {
    double gradient = 0.0;       // MicModel::gradient
    double curve_metres = 1.0;   // MicModel::curve_metres
    double spot = 0.0;           // from the centre of the cone, 0, to its edge, 1
    double distance_cm = 0.0;    // from the grille
};

class CabField {
public:
    CabField(const SpeakerModel& speaker, const BoxModel& box, const cabinets::CabinetInfo& cabinet,
             const MicPlacement& mic) noexcept;
    // The magnitude, linear, at hz > 0.
    double magnitude(double hz) const noexcept;

private:
    static constexpr int kRings = 24, kSpokes = 24;  // half a circle: the two halves mirror
    struct Element {
        double r = 1.0, cos_axis = 1.0;  // to the microphone
        double far_r = 1.0;              // to a point 1 m in front, on axis
    };
    // A point source: a neighbouring cone, the baffle's edge, a rear wave.
    struct Source {
        double path = 1.0, cos_mic = 1.0, sin_off = 0.0;
        double gain = 1.0;
        double corner_hz = 0.0;  // one-pole fall of an edge or rear path; 0: none
    };
    static constexpr int kMaxSources = 3 * static_cast<int>(cabinets::kMaxSpeakers);

    std::complex<double> pattern(double k, double r, double cos_axis) const noexcept;
    void add(Vec3 from, Vec3 normal, Vec3 mic, Vec3 axis, double lead_m, double gain, double corner_hz) noexcept;

    double gradient_ = 0.0, curve_metres_ = 1.0, cone_radius_ = 0.13, breakup_hz_ = 1000.0;
    Element element_[kRings][kSpokes];
    Source source_[kMaxSources];
    int sources_ = 0;
};

}  // namespace sonora::native::cab

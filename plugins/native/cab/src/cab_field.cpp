// SPDX-License-Identifier: GPL-3.0-or-later
#include "cab_field.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::cab {

namespace {

constexpr double kSoundSpeed = 343.0;  // m/s, 20 C
constexpr double kFarMetres = 1.0;     // where a maker's sheet is measured
// The baffle's edge and an open back's rear wave, as one inverted source each.
// Gains and corners are our choice: the edge scatters a part of the wave and
// less of it as the cone beams; the rear wave of an open back is whole at the
// bottom and stays behind the cabinet higher up.
constexpr double kEdgeGain = 0.25, kEdgeHz = 1500.0, kRearGain = 1.0, kRearHz = 600.0;

Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(Vec3 a, double s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Placed {
    Vec3 centre, normal;
};

// The front's coordinates: x right, y up from its middle, z out of it. On a
// slanted cabinet everything above the middle leans back about that line.
Vec3 on_front(double x, double y, double slant) noexcept {
    if (y <= 0.0) return {x, y, 0.0};
    return {x, y * std::cos(slant), -y * std::sin(slant)};
}

Placed place(const cabinets::SpeakerPlace& p, const BoxModel& box, double slant) noexcept {
    const double x = (p.x - 0.5) * box.width_m.v, y = (0.5 - p.y) * box.height_m.v;
    Placed out{on_front(x, y, slant), {0.0, 0.0, 1.0}};
    if (y > 0.0) out.normal = {0.0, std::sin(slant), std::cos(slant)};
    return out;
}

// The nearest point of the front's left, right, top or bottom edge; `sides`
// only the left and right ones.
Vec3 nearest_edge(const cabinets::SpeakerPlace& p, const BoxModel& box, double slant, bool sides,
                  double& along) noexcept {
    const double w = box.width_m.v, h = box.height_m.v;
    const double x = (p.x - 0.5) * w, y = (0.5 - p.y) * h;
    const double to_x = 0.5 * w - std::fabs(x), to_y = 0.5 * h - std::fabs(y);
    if (sides || to_x <= to_y) {
        along = to_x;
        return on_front(x < 0.0 ? -0.5 * w : 0.5 * w, y, slant);
    }
    along = to_y;
    return on_front(x, y < 0.0 ? -0.5 * h : 0.5 * h, slant);
}

}  // namespace

CabField::CabField(const SpeakerModel& speaker, const BoxModel& box, const cabinets::CabinetInfo& cabinet,
                   const MicPlacement& mic) noexcept
    : gradient_(mic.gradient),
      curve_metres_(std::max(mic.curve_metres, 0.01)),
      cone_radius_(speaker.cone_radius_m.v),
      breakup_hz_(std::max(speaker.breakup_hz.v, 1.0)) {
    const double slant = cabinet.slanted ? box.slant_degrees.v * dsp::kPi / 180.0 : 0.0;
    const std::uint32_t count = std::min(cabinet.speaker_count, cabinets::kMaxSpeakers);
    const std::uint32_t miked = box.miked < count ? box.miked : 0u;
    const double x = mic.spot * cone_radius_;
    const double z = (cabinets::kGrilleCm + std::max(mic.distance_cm, 0.0)) * 0.01;

    // The miked cone, in its own frame: its rim in the plane z = 0, its centre
    // the cone's depth behind it.
    for (int i = 0; i < kRings; ++i) {
        const double u = (i + 0.5) / kRings;
        const double rho = u * cone_radius_;
        const double ze = -speaker.cone_depth_m.v * (1.0 - u);
        for (int j = 0; j < kSpokes; ++j) {
            const double phi = dsp::kPi * (j + 0.5) / kSpokes;
            const double ex = rho * std::cos(phi), ey = rho * std::sin(phi);
            Element& e = element_[i][j];
            e.r = std::sqrt((x - ex) * (x - ex) + ey * ey + (z - ze) * (z - ze));
            e.cos_axis = (z - ze) / e.r;
            e.far_r = std::sqrt(rho * rho + (kFarMetres - ze) * (kFarMetres - ze));
        }
    }

    const Placed own = place(cabinet.place[miked], box, slant);
    const Vec3 axis = own.normal;  // the microphone looks back along it
    const Vec3 at = own.centre + Vec3{x, 0.0, 0.0} + axis * z;
    for (std::uint32_t s = 0; s < count; ++s) {
        const Placed p = place(cabinet.place[s], box, slant);
        if (s != miked) add(p.centre, p.normal, at, axis, 0.0, 1.0, 0.0);
        if (cabinet.back == cabinets::Back::Open) {
            double along = 0.0;
            const Vec3 edge = nearest_edge(cabinet.place[s], box, slant, true, along);
            add(edge, p.normal, at, axis, box.depth_m.v + along, -kRearGain, kRearHz);
        }
    }
    double along = 0.0;
    const Vec3 edge = nearest_edge(cabinet.place[miked], box, slant, false, along);
    add(edge, own.normal, at, axis, along, -kEdgeGain, kEdgeHz);
}

// `lead_m`: how far the wave has come before it leaves `from`.
void CabField::add(Vec3 from, Vec3 normal, Vec3 mic, Vec3 axis, double lead_m, double gain,
                   double corner_hz) noexcept {
    if (sources_ >= kMaxSources) return;
    const Vec3 d = mic - from;
    const double r = std::max(std::sqrt(dot(d, d)), 0.01);
    const double off = std::clamp(dot(d, normal) / r, -1.0, 1.0);
    Source& s = source_[sources_++];
    s.path = lead_m + r;
    s.cos_mic = std::clamp(dot(d, axis) / r, -1.0, 1.0);
    // An edge is a small source: it does not beam.
    s.sin_off = corner_hz > 0.0 ? 0.0 : std::sqrt(1.0 - off * off);
    s.gain = gain;
    s.corner_hz = corner_hz;
}

// A microphone of gradient share g: (1 - g) pressure and g of the velocity
// along its axis, which near a source is (1 + 1 / (jkr)) of a plane wave's.
std::complex<double> CabField::pattern(double k, double r, double cos_axis) const noexcept {
    return (1.0 - gradient_) + gradient_ * cos_axis * std::complex<double>(1.0, -1.0 / (k * r));
}

double CabField::magnitude(double hz) const noexcept {
    const double k = 2.0 * dsp::kPi * hz / kSoundSpeed;
    const double x = hz / breakup_hz_;
    const double lag = 0.5 * dsp::kPi * x * x / (1.0 + x * x);
    std::complex<double> near = 0.0, far = 0.0;
    for (int i = 0; i < kRings; ++i) {
        const double u = (i + 0.5) / kRings;
        // Above break-up the outer rings move less and late.
        const double y = u * x;
        const std::complex<double> ring = std::polar(u / (1.0 + y * y * y * y), -lag * u);
        std::complex<double> n = 0.0, f = 0.0;
        for (int j = 0; j < kSpokes; ++j) {
            const Element& e = element_[i][j];
            n += std::polar(1.0 / e.r, -k * e.r) * pattern(k, e.r, e.cos_axis);
            f += std::polar(1.0 / e.far_r, -k * e.far_r);
        }
        near += ring * n;
        far += ring * f;
    }
    // What a neighbouring cone, alike in all but place, puts out at 1 m.
    const double strength = std::abs(far) * kFarMetres;
    std::complex<double> total = near;
    for (int s = 0; s < sources_; ++s) {
        const Source& q = source_[s];
        const double beam = 0.5 * k * cone_radius_ * q.sin_off;
        double a = q.gain * strength / q.path * std::pow(1.0 + beam * beam, -0.75);
        if (q.corner_hz > 0.0) {
            const double c = hz / q.corner_hz;
            a /= std::sqrt(1.0 + c * c);
        }
        total += std::polar(1.0, -k * q.path) * a * pattern(k, q.path, q.cos_mic);
    }
    const double reference = std::abs(std::complex<double>(1.0, -gradient_ / (k * curve_metres_)));
    return std::abs(total) / (std::abs(far) * reference);
}

}  // namespace sonora::native::cab

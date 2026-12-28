// SPDX-License-Identifier: GPL-3.0-or-later
//
// (I - K Ji)^-1, the matrix of a CircuitCell's Newton step, for one valve and
// for two: K the network's port resistances, Ji the valves' slopes, three a
// valve (plate by grid, plate by plate, grid by grid). Internal to common/dsp.
#pragma once

#include <cmath>
#include <cstdint>
#include <type_traits>

#include "circuit_cell_impl.h"

namespace sonora::dsp::circuit_detail {

// The inverse of a 2 by 2; false when it is too near singular to trust. For a
// passive network round valves the determinant of I - K Ji is 1 or more.
inline bool invert2(double a, double b, double c, double d, double* inv) noexcept SONORA_RT {
    const double det = a * d - b * c;
    if (!(std::fabs(det) > 1e-3) || !std::isfinite(det)) return false;
    const double q = 1.0 / det;
    inv[0] = d * q;
    inv[1] = -b * q;
    inv[2] = -c * q;
    inv[3] = a * q;
    return true;
}

// (I - K Ji)^-1 for one valve.
inline bool newton_inverse(const double (&k)[kPorts][kPorts], const double* ji, double (&inv)[kPorts][kPorts],
                           std::integral_constant<std::uint32_t, 2>) noexcept SONORA_RT {
    double m[4];
    if (!invert2(1.0 - (k[0][0] * ji[0] + k[0][1] * ji[2]), -k[0][0] * ji[1],
                 -(k[1][0] * ji[0] + k[1][1] * ji[2]), 1.0 - k[1][0] * ji[1], m))
        return false;
    inv[0][0] = m[0];
    inv[0][1] = m[1];
    inv[1][0] = m[2];
    inv[1][1] = m[3];
    return true;
}

// And for two, by blocks: P Q / R S, a valve each. A block too near singular
// goes to Gauss-Jordan, which pivots.
inline bool newton_inverse(const double (&k)[kPorts][kPorts], const double* ji, double (&inv)[kPorts][kPorts],
                           std::integral_constant<std::uint32_t, 4>) noexcept SONORA_RT {
    double a[kPorts][kPorts];
    for (std::uint32_t r = 0; r < 4; ++r)
        for (std::uint32_t t = 0; t < 2; ++t) {
            const double* d = ji + 3 * t;
            const double *kr = k[r] + 2 * t;
            a[r][2 * t] = (r == 2 * t ? 1.0 : 0.0) - (kr[0] * d[0] + kr[1] * d[2]);
            a[r][2 * t + 1] = (r == 2 * t + 1 ? 1.0 : 0.0) - kr[0] * d[1];
        }
    double p[4], s[4];
    if (!invert2(a[0][0], a[0][1], a[1][0], a[1][1], p)) return invert(a, inv, 4);
    // X = R P^-1, Y = P^-1 Q
    const double x00 = a[2][0] * p[0] + a[2][1] * p[2], x01 = a[2][0] * p[1] + a[2][1] * p[3];
    const double x10 = a[3][0] * p[0] + a[3][1] * p[2], x11 = a[3][0] * p[1] + a[3][1] * p[3];
    const double y00 = p[0] * a[0][2] + p[1] * a[1][2], y01 = p[0] * a[0][3] + p[1] * a[1][3];
    const double y10 = p[2] * a[0][2] + p[3] * a[1][2], y11 = p[2] * a[0][3] + p[3] * a[1][3];
    if (!invert2(a[2][2] - (x00 * a[0][2] + x01 * a[1][2]), a[2][3] - (x00 * a[0][3] + x01 * a[1][3]),
                 a[3][2] - (x10 * a[0][2] + x11 * a[1][2]), a[3][3] - (x10 * a[0][3] + x11 * a[1][3]), s))
        return invert(a, inv, 4);
    const double z00 = s[0] * x00 + s[1] * x10, z01 = s[0] * x01 + s[1] * x11;
    const double z10 = s[2] * x00 + s[3] * x10, z11 = s[2] * x01 + s[3] * x11;
    inv[0][0] = p[0] + y00 * z00 + y01 * z10;
    inv[0][1] = p[1] + y00 * z01 + y01 * z11;
    inv[1][0] = p[2] + y10 * z00 + y11 * z10;
    inv[1][1] = p[3] + y10 * z01 + y11 * z11;
    inv[0][2] = -(y00 * s[0] + y01 * s[2]);
    inv[0][3] = -(y00 * s[1] + y01 * s[3]);
    inv[1][2] = -(y10 * s[0] + y11 * s[2]);
    inv[1][3] = -(y10 * s[1] + y11 * s[3]);
    inv[2][0] = -z00;
    inv[2][1] = -z01;
    inv[3][0] = -z10;
    inv[3][1] = -z11;
    inv[2][2] = s[0];
    inv[2][3] = s[1];
    inv[3][2] = s[2];
    inv[3][3] = s[3];
    return true;
}

}  // namespace sonora::dsp::circuit_detail

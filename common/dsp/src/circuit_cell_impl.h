// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitCell's insides, shared by circuit_matrices.cpp (the parts list turned
// into matrices, when it is prepared or a pot moves) and circuit_cell.cpp (the
// solve, sample by sample). The method is described in the latter.
#pragma once

#include "sonora/dsp/circuit_cell.h"

#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"
#include "triode_solve.h"

namespace sonora::dsp {

namespace circuit_detail {

constexpr std::uint32_t kNodes = kMaxNodes;
constexpr std::uint32_t kPorts = 2 * kMaxTriodes;          // vgk, vpk per valve
constexpr std::uint32_t kCaps = kMaxParts + kMaxTriodes;   // parts and Cgp
constexpr std::uint32_t kCols = kCaps + 3;                 // J, input, feedback, 1
constexpr double kMinOhms = 1.0;
constexpr double kMaxStepV = 1000.0;
// Far outside anything a cell reaches; only keeps the arithmetic bounded.
constexpr double kMaxInputV = 2000.0;
constexpr double kMaxPortV = 1e4;
// After a step this small Newton's quadratic error is about 1e-7 V at the
// grid; the plate moves some 100 times the grid (triode_solve.h).
constexpr double kGridTolV = 1e-4, kPlateTolV = 1e-2;

// Gauss-Jordan with partial pivoting of the leading n by n block; `a` is
// destroyed. False when singular or not finite.
template <class T, std::uint32_t N>
bool invert(T (&a)[N][N], T (&inv)[N][N], std::uint32_t n) noexcept {
    for (std::uint32_t r = 0; r < n; ++r)
        for (std::uint32_t c = 0; c < n; ++c) inv[r][c] = r == c ? T(1.0) : T(0.0);
    for (std::uint32_t col = 0; col < n; ++col) {
        std::uint32_t piv = col;
        for (std::uint32_t r = col + 1; r < n; ++r)
            if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        const double size = std::abs(a[piv][col]);
        if (!(size > 0.0) || !std::isfinite(size)) return false;
        if (piv != col) {
            for (std::uint32_t k = 0; k < n; ++k) {
                const T ta = a[col][k], ti = inv[col][k];
                a[col][k] = a[piv][k];
                inv[col][k] = inv[piv][k];
                a[piv][k] = ta;
                inv[piv][k] = ti;
            }
        }
        const T scale = T(1.0) / a[col][col];
        for (std::uint32_t k = 0; k < n; ++k) {
            a[col][k] *= scale;
            inv[col][k] *= scale;
        }
        for (std::uint32_t r = 0; r < n; ++r) {
            const T f = a[r][col];
            if (r == col || f == T(0.0)) continue;
            for (std::uint32_t k = 0; k < n; ++k) {
                a[r][k] -= f * a[col][k];
                inv[r][k] -= f * inv[col][k];
            }
        }
    }
    return true;
}

// An admittance between two nodes, in the full node matrix.
template <class T>
void stamp(T (&a)[kNodes][kNodes], Node from, Node to, T y) noexcept {
    if (from == to) return;
    a[from][from] += y;
    a[to][to] += y;
    a[from][to] -= y;
    a[to][from] -= y;
}

inline double taper(PotTaper law, double x) noexcept SONORA_RT {
    switch (law) {
        case PotTaper::Log: return tone_stack_log_taper(x);
        case PotTaper::ReverseLog: return 1.0 - tone_stack_log_taper(1.0 - x);
        case PotTaper::Linear: break;
    }
    return x;
}

// Cubic Hermite from values and slopes on a uniform grid (triode.h, Table).
struct Table {
    double lo = 0.0, hi = 0.0, inv_h = 0.0;
    int last = 0;
    std::vector<double> c;

    template <class F>
    void build(double from, double to, F law) {
        constexpr double per_volt = 128.0;
        const auto n = static_cast<std::uint32_t>((to - from) * per_volt) + 1;
        const double h = 1.0 / per_volt;
        lo = from;
        inv_h = per_volt;
        hi = from + (n - 1) * h;
        last = static_cast<int>(n) - 2;
        c.assign(static_cast<std::size_t>(n - 1) * 4, 0.0);
        double f0 = 0.0, d0 = 0.0;
        law(from, f0, d0);
        for (std::uint32_t i = 0; i + 1 < n; ++i) {
            double f1 = 0.0, d1 = 0.0;
            law(from + (i + 1) * h, f1, d1);
            double* k = &c[static_cast<std::size_t>(i) * 4];
            k[0] = f0;
            k[1] = d0 * h;
            k[2] = 3.0 * (f1 - f0) - (2.0 * d0 + d1) * h;
            k[3] = 2.0 * (f0 - f1) + (d0 + d1) * h;
            f0 = f1;
            d0 = d1;
        }
    }
    bool eval(double x, double& y, double& dy) const noexcept SONORA_RT {
        if (!(x >= lo && x < hi)) return false;
        const double t = (x - lo) * inv_h;
        int i = static_cast<int>(t);
        i = i > last ? last : i;
        const double s = t - static_cast<double>(i);
        const double* k = &c[static_cast<std::size_t>(i) * 4];
        y = k[0] + s * (k[1] + s * (k[2] + s * k[3]));
        dy = (k[1] + s * (2.0 * k[2] + s * 3.0 * k[3])) * inv_h;
        return true;
    }
};

struct Valve {
    TriodeDevice device;
    double inv_mu = 0.0;
    Table ik, ig;  // cathode current of vpk / mu + vgk; grid current of vgk

    void build(const TriodeDevice& d) {
        device = d;
        inv_mu = 1.0 / d.mu;
        // The published law read along one variable each (triode_currents).
        const double ku = std::ceil(36.0 / d.c) + 1.0;
        const double kg = std::ceil(36.0 / d.cg) + 1.0;
        ik.build(-ku, ku, [&](double u, double& y, double& dy) {
            const TriodeCurrents c = triode_currents(TriodeLaw::Dempwolf, device, u, 0.0);
            y = c.ip + c.ig;
            dy = c.dip_dvpk * device.mu;
        });
        ig.build(-kg, kg > 12.0 ? kg : 12.0, [&](double v, double& y, double& dy) {
            const TriodeCurrents c = triode_currents(TriodeLaw::Dempwolf, device, v, 0.0);
            y = c.ig;
            dy = c.dig_dvgk;
        });
    }
    // i = (ip, ig); ji = (dip/dvgk, dip/dvpk, dig/dvgk).
    void eval(double vgk, double vpk, double* i, double* ji) const noexcept SONORA_RT {
        double k, dk, g, dg;
        const double u = vpk * inv_mu + vgk;
        if (!ik.eval(u, k, dk)) triode_detail::tail_ik(device, u, k, dk);
        if (!ig.eval(vgk, g, dg)) triode_detail::tail_ig(device, vgk, g, dg);
        i[0] = k - g;
        i[1] = g;
        ji[0] = dk - dg;
        ji[1] = dk * inv_mu;
        ji[2] = dg;
    }
};

struct Cap {
    Node a = 0, b = 0;
    double farads = 0.0;
};

// v = T x + Ti i, for every node (known ones included).
struct Map {
    double t[kNodes][kCols];
    double ti[kNodes][kPorts];
};

// What one sample hands to the next.
struct State {
    double j[kCaps] = {};
    double v[kPorts] = {};
    double i[kPorts] = {};
    double ji[3 * kMaxTriodes] = {};
    double m[kPorts][kPorts] = {};  // (I - K Ji)^-1: the predictor and the slope
    bool at_rest = true;            // nothing but silence since the operating point
    bool failed = false;
};

}  // namespace circuit_detail

struct CircuitCell::Impl {
    static constexpr std::uint32_t kNodes = circuit_detail::kNodes, kPorts = circuit_detail::kPorts;
    static constexpr std::uint32_t kCaps = circuit_detail::kCaps, kCols = circuit_detail::kCols;
    using Cap = circuit_detail::Cap;
    using Map = circuit_detail::Map;
    using State = circuit_detail::State;
    using Valve = circuit_detail::Valve;

    CircuitSpec spec;
    bool ready = false;
    double fs = 0.0, input_v = 0.0;
    double controls[kMaxControls] = {};
    std::uint32_t control_count = 0;

    // Fixed by the topology.
    std::uint32_t free_count = 0;
    Node free_node[kNodes] = {};
    bool is_supply[kNodes] = {};
    double supply_v[kNodes] = {};
    Cap cap[kCaps] = {};
    std::uint32_t caps = 0, ports = 0;
    Node pos[kPorts] = {}, neg[kPorts] = {};
    Valve valve[kMaxTriodes];

    // Rebuilt when a pot moves.
    Map map = {};
    double wp[kPorts][kCols] = {};
    double k[kPorts][kPorts] = {};
    double wj[kCaps][kCols] = {};
    double ij[kCaps][kPorts] = {};

    State op, past, next;
    double op_node[kNodes] = {};
    bool op_stale = false;
    std::uint32_t max_iter = 0;
    std::uint64_t restart_count = 0;

    std::uint32_t cols() const noexcept { return caps + 3; }

    const char* describe(const CircuitSpec& s);
    template <class T>
    void stamp_resistive(T (&a)[kNodes][kNodes]) const noexcept;
    bool solve_map(const double (&a)[kNodes][kNodes], Map& out) const noexcept;
    bool build_matrices() noexcept SONORA_RT;
    bool solve_operating_point() noexcept SONORA_RT;
    bool newton_dc(const double* p, const double (&kdc)[kPorts][kPorts], double* v) const noexcept;
    void currents(const double* v, double* i, double* ji) const noexcept SONORA_RT;
    void jacobian(const double (&kk)[kPorts][kPorts], const double* ji, double (&a)[kPorts][kPorts]) const noexcept;
    void solve_sample(double input, double feedback, double* out) noexcept SONORA_RT;
    void write_outputs(const double* x, const double* i, double* out) const noexcept SONORA_RT;
};

template <class T>
void CircuitCell::Impl::stamp_resistive(T (&a)[kNodes][kNodes]) const noexcept {
    for (std::uint32_t r = 0; r < kNodes; ++r)
        for (std::uint32_t c = 0; c < kNodes; ++c) a[r][c] = T(0.0);
    for (const Part& part : spec.part) {
        if (part.kind == PartKind::End) break;
        if (part.kind == PartKind::Resistor) circuit_detail::stamp(a, part.a, part.b, T(1.0 / part.value.v));
        if (part.kind == PartKind::Pot) {
            const double f = circuit_detail::taper(part.taper, controls[part.control]);
            const double low = part.value.v * f, high = part.value.v * (1.0 - f);
            const double least = circuit_detail::kMinOhms;
            circuit_detail::stamp(a, part.w, part.b, T(1.0 / (low > least ? low : least)));
            circuit_detail::stamp(a, part.a, part.w, T(1.0 / (high > least ? high : least)));
        }
    }
}

}  // namespace sonora::dsp

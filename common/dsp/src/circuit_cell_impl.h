// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insides of CircuitCell, shared by circuit_cell.cpp (the audio thread's
// sample) and circuit_matrices.cpp (parts list to matrices, operating point).
#pragma once

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "triode_solve.h"

namespace sonora::dsp {

namespace circuit_detail {

constexpr std::uint32_t kNodes = kMaxNodes;
constexpr std::uint32_t kPorts = 2 * kMaxTriodes;         // vgk, vpk per valve
constexpr std::uint32_t kCaps = kMaxParts + kMaxTriodes;  // parts and Cgp
constexpr std::uint32_t kCols = kCaps + 3;                // J, input, feedback, 1
// A packed matrix's rows come in bands of four.
constexpr std::uint32_t kBand = 4;
constexpr std::uint32_t banded(std::uint32_t rows) noexcept { return (rows + kBand - 1) / kBand * kBand; }
constexpr std::uint32_t kFrontRows = kPorts + kMaxOutputs;
constexpr std::uint32_t kNextRows = banded(kCaps + kFrontRows);
constexpr std::uint32_t kNextCols = kCaps + 1 + 1 + 1;  // J, 1, input, feedback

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

// y = M x, M packed as bands of four rows, column after column within a band:
// the shape GCC and Clang put in vector registers at any -O2. y has room for
// whole bands.
inline void multiply(const double* m, std::uint32_t rows, std::uint32_t cols, const double* x,
                     double* y) noexcept SONORA_RT {
    for (std::uint32_t r = 0; r < rows; r += kBand) {
        double y0 = 0.0, y1 = 0.0, y2 = 0.0, y3 = 0.0;
        for (std::uint32_t c = 0; c < cols; ++c, m += kBand) {
            const double v = x[c];
            y0 += m[0] * v;
            y1 += m[1] * v;
            y2 += m[2] * v;
            y3 += m[3] * v;
        }
        y[r] = y0;
        y[r + 1] = y1;
        y[r + 2] = y2;
        y[r + 3] = y3;
    }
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

// One device's law, tabulated once and then only read.
struct Valve {
    TriodeDevice device;
    double inv_mu = 0.0;
    Table ik, ig;  // cathode current of vpk / mu + vgk; grid current of vgk

    explicit Valve(const TriodeDevice& d);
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
    // What j and the supplies alone give the ports and then the outputs: the
    // part of a solve() that a loop's passes share.
    double base[kFrontRows] = {};
    double v[kPorts] = {};
    double i[kPorts] = {};
    double ji[3 * kMaxTriodes] = {};
    double m[kPorts][kPorts] = {};  // (I - K Ji)^-1: the predictor and the slope
    bool at_rest = true;            // nothing but silence since the operating point
};

// The last solve(), until commit() makes it the past.
struct Trial {
    enum class Kind : std::uint8_t { None, Rest, Solved, Failed };
    double u = 0.0, f = 0.0;
    double v[kPorts] = {};
    double i[kPorts] = {};
    double ji[3 * kMaxTriodes] = {};
    double m[kPorts][kPorts] = {};
    Kind kind = Kind::None;
};

}  // namespace circuit_detail

struct ValveTables::Impl {
    std::vector<std::shared_ptr<const circuit_detail::Valve>> valve;
};

struct CircuitCell::Impl {
    static constexpr std::uint32_t kNodes = circuit_detail::kNodes;
    static constexpr std::uint32_t kPorts = circuit_detail::kPorts;
    static constexpr std::uint32_t kCaps = circuit_detail::kCaps;
    // The operating point's Newton: prepare() may take its time, the audio
    // thread starts from the last point and gives up early.
    static constexpr std::uint32_t kDcSteps = 200, kDcStepsRt = 30;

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
    circuit_detail::Cap cap[kCaps] = {};
    std::uint32_t caps = 0, ports = 0;
    Node pos[kPorts] = {}, neg[kPorts] = {};
    bool reads_feedback = false;  // else that column is zero, and left out
    std::uint32_t next_cols = 0;
    std::shared_ptr<const circuit_detail::Valve> valve[kMaxTriodes];

    // Rebuilt when a pot moves. The front's rows are the ports, then the
    // outputs. `next` gives the next sample's histories, then its base: what
    // the histories do is known before this sample's valves are solved, so the
    // processor works on both at once and only next_i waits for the currents.
    double k[kPorts][kPorts] = {};
    double out_i[kMaxOutputs][kPorts] = {};
    double front_u[circuit_detail::kFrontRows] = {}, front_f[circuit_detail::kFrontRows] = {};
    double front_w[circuit_detail::kFrontRows][kCaps + 1] = {};  // J, 1
    double next_w[circuit_detail::kNextRows * circuit_detail::kNextCols] = {};
    double next_i[circuit_detail::kNextRows][kPorts] = {};

    circuit_detail::State op, past;
    circuit_detail::Trial trial;
    double op_node[kNodes] = {};
    bool op_stale = false;
    std::uint32_t max_iter = 0;
    std::uint64_t restart_count = 0;

    // circuit_matrices.cpp
    const char* describe(const CircuitSpec& s);
    template <class T>
    void stamp_resistive(T (&a)[kNodes][kNodes]) const noexcept;
    bool solve_map(const double (&a)[kNodes][kNodes], std::uint32_t first_col,
                   circuit_detail::Map& out) const noexcept SONORA_RT;
    bool build_matrices() noexcept SONORA_RT;
    void jacobian(const double (&kk)[kPorts][kPorts], const double* ji, double (&a)[kPorts][kPorts]) const
        noexcept SONORA_RT;
    bool newton_dc(const double* p, const double (&kdc)[kPorts][kPorts], std::uint32_t steps, double* v) const
        noexcept SONORA_RT;
    // `first`: from no knowledge, in prepare(). Otherwise from the last point,
    // in bounded time; on failure that point stays, and stays stale.
    bool solve_operating_point(bool first) noexcept SONORA_RT;

    // circuit_cell.cpp
    void currents(const double* v, double* i, double* ji) const noexcept SONORA_RT {
        for (std::uint32_t t = 0; t < spec.triodes; ++t) valve[t]->eval(v[2 * t], v[2 * t + 1], i + 2 * t, ji + 3 * t);
    }
    void refresh_base(circuit_detail::State& s) const noexcept SONORA_RT;
    void rest() noexcept SONORA_RT;
    void settle() noexcept SONORA_RT;
    template <std::uint32_t P>
    bool newton(const double* p) noexcept SONORA_RT;
    void solve_sample(double input, double feedback, double* out) noexcept SONORA_RT;
    template <std::uint32_t P>
    void advance() noexcept SONORA_RT;
};

}  // namespace sonora::dsp

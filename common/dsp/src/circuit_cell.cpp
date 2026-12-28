// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitCell (ADR-0417 section 2). Modified nodal analysis with trapezoidal
// companion models for the capacitors (L. O. Chua and P.-M. Lin,
// *Computer-Aided Analysis of Electronic Circuits*, 1975), reduced to the
// valves' port voltages as in the DK method (D. T. Yeh, J. S. Abel and J. O.
// Smith, IEEE TASLP 18(4), 2010). Every node voltage is linear in
// x = (capacitor histories J, input, feedback, 1) and in the valve currents i:
//
//   v = T x + Ti i
//
// so one mapping gives the ports (p + K i), the outputs and the next J, and
// the same code solves the operating point (capacitors left out).
//
// Valves: Dempwolf and Zölzer, DAFx-11 (triode.h), tabulated as TriodeStage
// tabulates it, with the grid-plate capacitance; Cgk and Cpk are left out for
// the reason triode.h gives.
//
// Pots (the netlist writer must use the same laws): Linear is the position,
// Log is tone_stack_log_taper (9 % at noon), ReverseLog its mirror. No
// section goes under 1 ohm.
#include "sonora/dsp/circuit_cell.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"
#include "triode_solve.h"

namespace sonora::dsp {

namespace {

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

double taper(PotTaper law, double x) noexcept SONORA_RT {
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

}  // namespace

struct CircuitCell::Impl {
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

// Checks the parts list and lists what never changes. Null when it is good.
const char* CircuitCell::Impl::describe(const CircuitSpec& s) {
    spec = s;
    free_count = caps = ports = 0;
    bool used[kNodes] = {};
    for (std::uint32_t n = 0; n < kNodes; ++n) {
        is_supply[n] = false;
        supply_v[n] = 0.0;
    }
    if (s.triodes > kMaxTriodes) return "too many triodes";
    if (s.outputs < 1 || s.outputs > kMaxOutputs) return "the number of outputs is out of range";
    const auto use = [&](Node n) {
        if (n >= kNodes) return false;
        used[n] = true;
        return true;
    };
    for (const Part& part : s.part) {
        if (part.kind == PartKind::End) break;
        if (part.kind == PartKind::Supply) {
            if (!use(part.a) || part.a < kFirstFree) return "a supply holds a node it cannot";
            if (is_supply[part.a] || !std::isfinite(part.value.v)) return "a supply is doubled or not finite";
            is_supply[part.a] = true;
            supply_v[part.a] = part.value.v;
            continue;
        }
        if (!use(part.a) || !use(part.b)) return "a part names a node out of range";
        if (!(part.value.v > 0.0) || !std::isfinite(part.value.v)) return "a part's value is not positive";
        if (part.kind == PartKind::Capacitor) cap[caps++] = {part.a, part.b, part.value.v};
        if (part.kind == PartKind::Pot) {
            if (!use(part.w)) return "a part names a node out of range";
            if (part.control >= control_count) return "a part names a control out of range";
        }
    }
    for (std::uint32_t t = 0; t < s.triodes; ++t) {
        const TriodeAt& at = s.triode[t];
        if (!use(at.grid) || !use(at.plate) || !use(at.cathode)) return "a valve names a node out of range";
        const TriodeDevice& d = at.device;
        if (!(d.mu > 0.0 && d.c > 0.0 && d.cg > 0.0 && d.c_gp >= 0.0)) return "a valve's figures are not positive";
        pos[ports] = at.grid;
        neg[ports++] = at.cathode;
        pos[ports] = at.plate;
        neg[ports++] = at.cathode;
        if (d.c_gp > 0.0) cap[caps++] = {at.grid, at.plate, d.c_gp};
    }
    for (std::uint32_t o = 0; o < s.outputs; ++o)
        if (!use(s.output[o])) return "an output names a node out of range";

    // A node floats when no chain of resistors reaches a held voltage: there
    // is then no operating point, whatever capacitors and valves touch it.
    bool reached[kNodes] = {};
    for (std::uint32_t n = 0; n < kNodes; ++n) reached[n] = n < kFirstFree || is_supply[n];
    for (std::uint32_t pass = 0; pass < kNodes; ++pass) {
        const auto join = [&](Node a, Node b) {
            if (reached[a] || reached[b]) reached[a] = reached[b] = true;
        };
        for (const Part& part : s.part) {
            if (part.kind == PartKind::End) break;
            if (part.kind == PartKind::Resistor) join(part.a, part.b);
            if (part.kind == PartKind::Pot) {
                join(part.a, part.w);
                join(part.w, part.b);
            }
        }
    }
    for (std::uint32_t n = kFirstFree; n < kNodes; ++n) {
        if (!used[n] || is_supply[n]) continue;
        if (!reached[n]) return "a node floats";
        free_node[free_count++] = static_cast<Node>(n);
    }
    return nullptr;
}

template <class T>
void CircuitCell::Impl::stamp_resistive(T (&a)[kNodes][kNodes]) const noexcept {
    for (std::uint32_t r = 0; r < kNodes; ++r)
        for (std::uint32_t c = 0; c < kNodes; ++c) a[r][c] = T(0.0);
    for (const Part& part : spec.part) {
        if (part.kind == PartKind::End) break;
        if (part.kind == PartKind::Resistor) stamp(a, part.a, part.b, T(1.0 / part.value.v));
        if (part.kind == PartKind::Pot) {
            const double f = taper(part.taper, controls[part.control]);
            const double low = part.value.v * f, high = part.value.v * (1.0 - f);
            stamp(a, part.w, part.b, T(1.0 / (low > kMinOhms ? low : kMinOhms)));
            stamp(a, part.a, part.w, T(1.0 / (high > kMinOhms ? high : kMinOhms)));
        }
    }
}

bool CircuitCell::Impl::solve_map(const double (&a)[kNodes][kNodes], Map& out) const noexcept {
    double aff[kNodes][kNodes], s[kNodes][kNodes];
    const std::uint32_t n = free_count;
    for (std::uint32_t r = 0; r < n; ++r)
        for (std::uint32_t c = 0; c < n; ++c) aff[r][c] = a[free_node[r]][free_node[c]];
    if (!invert(aff, s, n)) return false;

    const std::uint32_t u = caps, f = caps + 1, one = caps + 2;
    for (std::uint32_t node = 0; node < kNodes; ++node) {
        for (std::uint32_t c = 0; c < cols(); ++c) out.t[node][c] = 0.0;
        for (std::uint32_t c = 0; c < kPorts; ++c) out.ti[node][c] = 0.0;
        if (is_supply[node]) out.t[node][one] = supply_v[node];
    }
    out.t[kInput][u] = 1.0;
    out.t[kFeedback][f] = 1.0;

    // The free rows' right-hand side: histories, what the held nodes push
    // through the matrix, and the valves' currents.
    double rhs[kNodes][kCols], rhs_i[kNodes][kPorts];
    for (std::uint32_t r = 0; r < n; ++r) {
        const Node node = free_node[r];
        for (std::uint32_t m = 0; m < caps; ++m)
            rhs[r][m] = (cap[m].a == node ? 1.0 : 0.0) - (cap[m].b == node ? 1.0 : 0.0);
        rhs[r][u] = -a[node][kInput];
        rhs[r][f] = -a[node][kFeedback];
        double held = 0.0;
        for (std::uint32_t h = kFirstFree; h < kNodes; ++h)
            if (is_supply[h]) held -= a[node][h] * supply_v[h];
        rhs[r][one] = held;
        // Currents are ordered (ip, ig) per valve and ports (vgk, vpk), so
        // current c leaves the node port c ^ 1 starts at, into the cathode.
        for (std::uint32_t c = 0; c < ports; ++c)
            rhs_i[r][c] = (neg[c] == node ? 1.0 : 0.0) - (pos[c ^ 1u] == node ? 1.0 : 0.0);
    }
    for (std::uint32_t r = 0; r < n; ++r) {
        const Node node = free_node[r];
        for (std::uint32_t c = 0; c < cols(); ++c) {
            double acc = 0.0;
            for (std::uint32_t q = 0; q < n; ++q) acc += s[r][q] * rhs[q][c];
            out.t[node][c] = acc;
        }
        for (std::uint32_t c = 0; c < ports; ++c) {
            double acc = 0.0;
            for (std::uint32_t q = 0; q < n; ++q) acc += s[r][q] * rhs_i[q][c];
            out.ti[node][c] = acc;
        }
    }
    return true;
}

bool CircuitCell::Impl::build_matrices() noexcept {
    double a[kNodes][kNodes];
    stamp_resistive(a);
    for (std::uint32_t m = 0; m < caps; ++m) stamp(a, cap[m].a, cap[m].b, 2.0 * cap[m].farads * fs);
    if (!solve_map(a, map)) return false;
    for (std::uint32_t p = 0; p < ports; ++p) {
        for (std::uint32_t c = 0; c < cols(); ++c) wp[p][c] = map.t[pos[p]][c] - map.t[neg[p]][c];
        for (std::uint32_t c = 0; c < ports; ++c) k[p][c] = map.ti[pos[p]][c] - map.ti[neg[p]][c];
    }
    // Trapezoidal companion: J' = 2 gc (va - vb) - J.
    for (std::uint32_t m = 0; m < caps; ++m) {
        const double two = 4.0 * cap[m].farads * fs;
        for (std::uint32_t c = 0; c < cols(); ++c)
            wj[m][c] = two * (map.t[cap[m].a][c] - map.t[cap[m].b][c]) - (c == m ? 1.0 : 0.0);
        for (std::uint32_t c = 0; c < ports; ++c) ij[m][c] = two * (map.ti[cap[m].a][c] - map.ti[cap[m].b][c]);
    }
    return true;
}

void CircuitCell::Impl::currents(const double* v, double* i, double* ji) const noexcept {
    for (std::uint32_t t = 0; t < spec.triodes; ++t) valve[t].eval(v[2 * t], v[2 * t + 1], i + 2 * t, ji + 3 * t);
}

// A = I - K Ji, the Newton matrix of v = p + K i(v).
void CircuitCell::Impl::jacobian(const double (&kk)[kPorts][kPorts], const double* ji,
                                 double (&a)[kPorts][kPorts]) const noexcept {
    for (std::uint32_t r = 0; r < ports; ++r) {
        for (std::uint32_t c = 0; c < ports; c += 2) {
            const double* d = ji + 3 * (c / 2);
            a[r][c] = (r == c ? 1.0 : 0.0) - (kk[r][c] * d[0] + kk[r][c + 1] * d[2]);
            a[r][c + 1] = (r == c + 1 ? 1.0 : 0.0) - kk[r][c] * d[1];
        }
    }
}

// Damped Newton at DC, at most 200 steps, from the voltages given.
bool CircuitCell::Impl::newton_dc(const double* p, const double (&kdc)[kPorts][kPorts], double* v) const noexcept {
    for (std::uint32_t it = 0; it < 200; ++it) {
        double i[kPorts], ji[3 * kMaxTriodes], a[kPorts][kPorts], inv[kPorts][kPorts], f[kPorts];
        currents(v, i, ji);
        for (std::uint32_t r = 0; r < ports; ++r) {
            double acc = p[r] - v[r];
            for (std::uint32_t c = 0; c < ports; ++c) acc += kdc[r][c] * i[c];
            f[r] = acc;
        }
        jacobian(kdc, ji, a);
        if (!invert(a, inv, ports)) return false;
        double d[kPorts], big = 0.0;
        for (std::uint32_t r = 0; r < ports; ++r) {
            double acc = 0.0;
            for (std::uint32_t c = 0; c < ports; ++c) acc += inv[r][c] * f[c];
            d[r] = acc;
            big = std::fmax(big, std::fabs(acc));
        }
        if (!std::isfinite(big)) return false;
        const double scale = big > 10.0 ? 10.0 / big : 1.0;
        for (std::uint32_t r = 0; r < ports; ++r) v[r] += scale * d[r];
        if (big < 1e-9) return true;
    }
    return false;
}

// The capacitors open: fills `op` and `op_node`. Bounded, so a reset() after a
// moved pot may run it.
bool CircuitCell::Impl::solve_operating_point() noexcept {
    double a[kNodes][kNodes];
    stamp_resistive(a);
    Map dc;
    if (!solve_map(a, dc)) return false;
    double p[kPorts] = {}, kdc[kPorts][kPorts] = {}, vmax = 0.0;
    for (std::uint32_t n = 0; n < kNodes; ++n)
        if (is_supply[n]) vmax = std::fmax(vmax, std::fabs(supply_v[n]));
    const std::uint32_t u = caps, one = caps + 2;
    for (std::uint32_t r = 0; r < ports; ++r) {
        p[r] = (dc.t[pos[r]][u] - dc.t[neg[r]][u]) * input_v + dc.t[pos[r]][one] - dc.t[neg[r]][one];
        for (std::uint32_t c = 0; c < ports; ++c) kdc[r][c] = dc.ti[pos[r]][c] - dc.ti[neg[r]][c];
    }
    State s;
    if (ports > 0) {
        double v[kPorts] = {};
        for (std::uint32_t r = 0; r < ports; ++r) v[r] = (r & 1) != 0 ? 0.5 * vmax : -1.0;
        bool ok = newton_dc(p, kdc, v);
        if (!ok) {
            // Source stepping, when the direct start is too far.
            for (std::uint32_t r = 0; r < ports; ++r) v[r] = 0.0;
            for (int step = 1; step <= 20; ++step) {
                double scaled[kPorts];
                for (std::uint32_t r = 0; r < ports; ++r) scaled[r] = p[r] * (step / 20.0);
                ok = newton_dc(scaled, kdc, v);
            }
        }
        if (!ok) return false;
        for (std::uint32_t r = 0; r < ports; ++r) s.v[r] = v[r];
        currents(v, s.i, s.ji);
        double m[kPorts][kPorts];
        jacobian(k, s.ji, m);  // the predictor uses the running circuit's K
        if (!invert(m, s.m, ports)) return false;
    }
    for (std::uint32_t n = 0; n < kNodes; ++n) {
        double acc = dc.t[n][u] * input_v + dc.t[n][one];
        for (std::uint32_t c = 0; c < ports; ++c) acc += dc.ti[n][c] * s.i[c];
        op_node[n] = acc;
    }
    for (std::uint32_t m = 0; m < caps; ++m)
        s.j[m] = 2.0 * cap[m].farads * fs * (op_node[cap[m].a] - op_node[cap[m].b]);
    op = s;
    op_stale = false;
    return true;
}

void CircuitCell::Impl::write_outputs(const double* x, const double* i, double* out) const noexcept {
    for (std::uint32_t o = 0; o < spec.outputs; ++o) {
        const Node node = spec.output[o];
        double acc = 0.0;
        for (std::uint32_t c = 0; c < cols(); ++c) acc += map.t[node][c] * x[c];
        for (std::uint32_t c = 0; c < ports; ++c) acc += map.ti[node][c] * i[c];
        out[o] = acc;
    }
}

void CircuitCell::Impl::solve_sample(double input, double feedback, double* out) noexcept {
    double u = std::isfinite(input) ? clamp(input, -kMaxInputV, kMaxInputV) : input_v;
    const double f = std::isfinite(feedback) ? clamp(feedback, -kMaxInputV, kMaxInputV) : 0.0;

    // Silence at rest is rest, to the bit: the operating point is only as
    // exact as its own solve, and a host's preroll must not move the state.
    if (past.at_rest && u == input_v && f == 0.0) {
        next = past;
        for (std::uint32_t o = 0; o < spec.outputs; ++o) out[o] = op_node[spec.output[o]];
        return;
    }

    double x[kCols];
    for (std::uint32_t m = 0; m < caps; ++m) x[m] = past.j[m];
    x[caps] = u;
    x[caps + 1] = f;
    x[caps + 2] = 1.0;

    double p[kPorts], v[kPorts], i[kPorts], r0[kPorts];
    double ji[3 * kMaxTriodes] = {};
    for (std::uint32_t r = 0; r < ports; ++r) {
        double acc = 0.0;
        for (std::uint32_t c = 0; c < cols(); ++c) acc += wp[r][c] * x[c];
        p[r] = acc;
        for (std::uint32_t c = 0; c < ports; ++c) acc += k[r][c] * past.i[c];
        r0[r] = acc - past.v[r];
    }
    // Predictor: one step from the last solution with its own Jacobian.
    for (std::uint32_t r = 0; r < ports; ++r) {
        double acc = past.v[r];
        for (std::uint32_t c = 0; c < ports; ++c) acc += past.m[r][c] * r0[c];
        v[r] = acc;
    }
    // Across a change of regime that Jacobian is the wrong one (from cut-off
    // it sees nothing to hold the grid; triode_solve.h). Start no further
    // into grid current than +1 V, nor lower on a plate than 10 V, unless
    // the valve was already there.
    for (std::uint32_t r = 0; r < ports; r += 2) {
        v[r] = std::fmin(v[r], std::fmax(1.0, past.v[r]));
        v[r + 1] = std::fmax(v[r + 1], std::fmin(10.0, past.v[r + 1]));
    }

    std::uint32_t it = 0;
    bool converged = ports == 0;
    double a[kPorts][kPorts], inv[kPorts][kPorts] = {};
    while (!converged && it < CircuitCell::kMaxIterations) {
        ++it;
        currents(v, i, ji);
        double res[kPorts], d[kPorts], big = 0.0;
        for (std::uint32_t r = 0; r < ports; ++r) {
            double acc = p[r] - v[r];
            for (std::uint32_t c = 0; c < ports; ++c) acc += k[r][c] * i[c];
            res[r] = acc;
        }
        jacobian(k, ji, a);
        if (!invert(a, inv, ports)) break;
        converged = true;
        for (std::uint32_t r = 0; r < ports; ++r) {
            double acc = 0.0;
            for (std::uint32_t c = 0; c < ports; ++c) acc += inv[r][c] * res[c];
            d[r] = acc;
            big = std::fmax(big, std::fabs(acc));
            converged = converged && std::fabs(acc) < ((r & 1) != 0 ? kPlateTolV : kGridTolV);
        }
        // Against an absurd Jacobian only (triode_solve.h: not damping).
        const double scale = big > kMaxStepV ? kMaxStepV / big : 1.0;
        for (std::uint32_t r = 0; r < ports; ++r) {
            d[r] *= scale;
            v[r] += d[r];
        }
        // The currents at the new point, to first order.
        for (std::uint32_t t = 0; t < spec.triodes; ++t) {
            const std::uint32_t g = 2 * t;
            i[g] += ji[3 * t] * d[g] + ji[3 * t + 1] * d[g + 1];
            i[g + 1] += ji[3 * t + 2] * d[g];
        }
    }
    if (it > max_iter) max_iter = it;

    bool sane = converged;
    for (std::uint32_t r = 0; r < ports; ++r) sane = sane && std::fabs(v[r]) <= kMaxPortV && std::isfinite(i[r]);
    if (sane) {
        for (std::uint32_t m = 0; m < caps; ++m) {
            double acc = 0.0;
            for (std::uint32_t c = 0; c < cols(); ++c) acc += wj[m][c] * x[c];
            for (std::uint32_t c = 0; c < ports; ++c) acc += ij[m][c] * i[c];
            next.j[m] = acc;
            sane = sane && std::isfinite(acc);
        }
    }
    if (!sane) {
        // Left in place, a state Newton could not hold feeds the histories.
        next = op;
        next.at_rest = !op_stale;
        next.failed = true;
        for (std::uint32_t o = 0; o < spec.outputs; ++o) out[o] = op_node[spec.output[o]];
        return;
    }
    for (std::uint32_t r = 0; r < ports; ++r) {
        next.v[r] = v[r];
        next.i[r] = i[r];
        for (std::uint32_t c = 0; c < ports; ++c) next.m[r][c] = inv[r][c];
    }
    for (std::uint32_t t = 0; t < 3 * spec.triodes; ++t) next.ji[t] = ji[t];
    next.at_rest = false;
    next.failed = false;
    write_outputs(x, i, out);
}

CircuitCell::CircuitCell() : p_(std::make_unique<Impl>()) {}
CircuitCell::~CircuitCell() = default;
CircuitCell::CircuitCell(CircuitCell&&) noexcept = default;
CircuitCell& CircuitCell::operator=(CircuitCell&&) noexcept = default;

bool CircuitCell::prepare(const CircuitSpec& spec, double sample_rate, double input_v, const double* controls,
                          std::uint32_t control_count, const char** error) {
    Impl& d = *p_;
    d.ready = false;
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (!(sample_rate > 0.0) || !std::isfinite(sample_rate)) return fail("the sample rate is not positive");
    if (!std::isfinite(input_v)) return fail("the input's rest voltage is not finite");
    if (control_count > kMaxControls || (control_count > 0 && controls == nullptr))
        return fail("the controls are out of range");
    d.fs = sample_rate;
    d.input_v = input_v;
    d.control_count = control_count;
    for (std::uint32_t c = 0; c < kMaxControls; ++c)
        d.controls[c] = c < control_count && std::isfinite(controls[c]) ? clamp(controls[c], 0.0, 1.0) : 0.0;
    if (const char* why = d.describe(spec)) return fail(why);
    for (std::uint32_t t = 0; t < d.spec.triodes; ++t) d.valve[t].build(d.spec.triode[t].device);
    if (!d.build_matrices() || !d.solve_operating_point()) return fail("there is no operating point");
    d.restart_count = 0;
    d.ready = true;
    reset();
    return true;
}

void CircuitCell::reset() noexcept {
    Impl& d = *p_;
    if (!d.ready) return;
    if (d.op_stale) d.solve_operating_point();
    d.past = d.op;
    d.next = d.op;
    d.max_iter = 0;
}

void CircuitCell::set_controls(const double* controls) noexcept {
    Impl& d = *p_;
    if (!d.ready || controls == nullptr) return;
    bool moved = false;
    for (const Part& part : d.spec.part) {
        if (part.kind == PartKind::End) break;
        if (part.kind != PartKind::Pot || !std::isfinite(controls[part.control])) continue;
        const double x = clamp(controls[part.control], 0.0, 1.0);
        if (x == d.controls[part.control]) continue;
        d.controls[part.control] = x;
        moved = true;
    }
    if (!moved || !d.build_matrices()) return;
    // The histories stay, so charge is kept. At rest there is nothing to
    // keep: move to the new operating point. Otherwise reset() will.
    if (d.past.at_rest && d.solve_operating_point()) {
        d.past = d.op;
        d.next = d.op;
    } else {
        d.op_stale = true;
    }
}

void CircuitCell::solve(double input, double feedback, double* out) noexcept {
    if (!p_->ready) {
        out[0] = 0.0;
        return;
    }
    p_->solve_sample(input, feedback, out);
}

void CircuitCell::commit() noexcept {
    Impl& d = *p_;
    if (d.next.failed) ++d.restart_count;
    d.past = d.next;
    d.past.failed = false;
}

double CircuitCell::feedback_slope(std::uint32_t output) const noexcept {
    const Impl& d = *p_;
    if (!d.ready || output >= d.spec.outputs || d.next.failed) return 0.0;
    const Node node = d.spec.output[output];
    const std::uint32_t f = d.caps + 1;
    // dv/df = (I - K Ji)^-1 dp/df; di/df = Ji dv/df.
    double dv[kPorts] = {};
    for (std::uint32_t r = 0; r < d.ports; ++r)
        for (std::uint32_t c = 0; c < d.ports; ++c) dv[r] += d.next.m[r][c] * d.wp[c][f];
    double slope = d.map.t[node][f];
    for (std::uint32_t t = 0; t < d.spec.triodes; ++t) {
        const std::uint32_t g = 2 * t;
        const double* ji = d.next.ji + 3 * t;
        slope += d.map.ti[node][g] * (ji[0] * dv[g] + ji[1] * dv[g + 1]);
        slope += d.map.ti[node][g + 1] * (ji[2] * dv[g]);
    }
    return slope;
}

double CircuitCell::rest_voltage(Node n) const noexcept { return n < kNodes ? p_->op_node[n] : 0.0; }

std::complex<double> CircuitCell::small_signal(double hz, std::uint32_t output) const {
    using C = std::complex<double>;
    const Impl& d = *p_;
    if (!d.ready || output >= d.spec.outputs) return 0.0;
    C a[kNodes][kNodes];
    d.stamp_resistive(a);
    const C jw(0.0, kTwoPi * hz);
    for (std::uint32_t m = 0; m < d.caps; ++m) stamp(a, d.cap[m].a, d.cap[m].b, jw * d.cap[m].farads);
    // The linearised valves: current into the cathode, by node voltages.
    for (std::uint32_t t = 0; t < d.spec.triodes; ++t) {
        const TriodeAt& at = d.spec.triode[t];
        const double* ji = d.op.ji + 3 * t;
        const auto source = [&](Node from, double dvgk, double dvpk) {
            const auto row = [&](Node r, double sign) {
                a[r][at.grid] += sign * dvgk;
                a[r][at.plate] += sign * dvpk;
                a[r][at.cathode] -= sign * (dvgk + dvpk);
            };
            row(from, 1.0);
            row(at.cathode, -1.0);
        };
        source(at.plate, ji[0], ji[1]);
        source(at.grid, ji[2], 0.0);
    }
    C aff[kNodes][kNodes], z[kNodes][kNodes];
    for (std::uint32_t r = 0; r < d.free_count; ++r)
        for (std::uint32_t c = 0; c < d.free_count; ++c) aff[r][c] = a[d.free_node[r]][d.free_node[c]];
    if (!invert(aff, z, d.free_count)) return 0.0;
    const Node node = d.spec.output[output];
    if (node == kInput) return 1.0;
    for (std::uint32_t r = 0; r < d.free_count; ++r) {
        if (d.free_node[r] != node) continue;
        C v = 0.0;
        for (std::uint32_t c = 0; c < d.free_count; ++c) v -= z[r][c] * a[d.free_node[c]][kInput];
        return v;
    }
    return 0.0;  // ground, feedback or a supply: no signal
}

std::uint32_t CircuitCell::max_iterations_seen() const noexcept { return p_->max_iter; }
std::uint64_t CircuitCell::restarts() const noexcept { return p_->restart_count; }

void CircuitCell::copy_state(const CircuitCell& from) noexcept {
    p_->past = from.p_->past;
    p_->next = from.p_->next;
}

}  // namespace sonora::dsp

// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitCell's set-up (circuit_cell.cpp has the method): the parts list
// checked, its matrices, the operating point and the small signal. A turning
// pot runs build_matrices() and the operating point on the audio thread.
//
// Pots (the netlist writer must use the same laws): Linear is the position,
// Log is tone_stack_log_taper (9 % at noon), ReverseLog its mirror. No
// section goes under 1 ohm.
#include <algorithm>

#include "circuit_cell_impl.h"
#include "sonora/dsp/tone_stack.h"

namespace sonora::dsp {

using namespace circuit_detail;

namespace {

constexpr double kMinOhms = 1.0;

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

// Puts M[row][col] where multiply() reads it.
void put(double* packed, std::uint32_t cols, std::uint32_t row, std::uint32_t col, double v) noexcept SONORA_RT {
    packed[(row / kBand * cols + col) * kBand + row % kBand] = v;
}

}  // namespace

namespace circuit_detail {

Valve::Valve(const TriodeDevice& d) : device(d), inv_mu(1.0 / d.mu) {
    // The published law read along one variable each (triode_currents).
    constexpr double kPerVolt = 128.0;
    const double ku = std::ceil(36.0 / d.c) + 1.0;
    const double kg = std::ceil(36.0 / d.cg) + 1.0;
    ik.build(-ku, ku, kPerVolt, [&](double u, double& y, double& dy) {
        const TriodeCurrents c = triode_currents(TriodeLaw::Dempwolf, device, u, 0.0);
        y = c.ip + c.ig;
        dy = c.dip_dvpk * device.mu;
    });
    ig.build(-kg, kg > 12.0 ? kg : 12.0, kPerVolt, [&](double v, double& y, double& dy) {
        const TriodeCurrents c = triode_currents(TriodeLaw::Dempwolf, device, v, 0.0);
        y = c.ig;
        dy = c.dig_dvgk;
    });
}

}  // namespace circuit_detail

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
    if (chained) {
        if (s.outputs != 1) return "a cell that feeds another has two outputs";
        std::uint32_t parts = 0;
        while (parts < kMaxParts && spec.part[parts].kind != PartKind::End) ++parts;
        for (std::uint32_t n = parts - std::min(parts, s.load_parts); n < parts; ++n) spec.part[n] = Part{};
    }
    const auto use = [&](Node n) {
        if (n >= kNodes) return false;
        used[n] = true;
        return true;
    };
    for (const Part& part : spec.part) {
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
    // A capacitor between held voltages moves nothing: it would only cost a row.
    // From the source of a joined cell it still draws on the stage before.
    const auto held = [&](Node n) { return n < kFirstFree || is_supply[n]; };
    const auto drawn = [&](const Cap& c) { return joined && (c.a == kInput || c.b == kInput); };
    std::uint32_t kept = 0;
    for (std::uint32_t m = 0; m < caps; ++m)
        if (cap[m].a != cap[m].b && (drawn(cap[m]) || !(held(cap[m].a) && held(cap[m].b)))) cap[kept++] = cap[m];
    caps = kept;
    for (std::uint32_t o = 0; o < s.outputs; ++o)
        if (!use(s.output[o])) return "an output names a node out of range";

    // A node floats when no chain of resistors reaches a held voltage: there
    // is then no operating point, whatever capacitors and valves touch it.
    bool reached[kNodes] = {};
    for (std::uint32_t n = 0; n < kNodes; ++n) reached[n] = held(static_cast<Node>(n));
    for (std::uint32_t pass = 0; pass < kNodes; ++pass) {
        const auto join = [&](Node a, Node b) {
            if (reached[a] || reached[b]) reached[a] = reached[b] = true;
        };
        for (const Part& part : spec.part) {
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
    reads_feedback = used[kFeedback];
    next_cols = caps + (reads_feedback ? 3 : 2) + (chained ? 1 : 0) + ports;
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

// Columns before `first_col` are left unset: the operating point has no use
// for the histories'.
bool CircuitCell::Impl::solve_map(const double (&a)[kNodes][kNodes], std::uint32_t first_col, Map& out) const noexcept {
    double aff[kNodes][kNodes], s[kNodes][kNodes];
    const std::uint32_t n = free_count, u = caps, f = caps + 1, one = caps + 2;
    std::uint32_t row_of[kNodes];
    for (std::uint32_t node = 0; node < kNodes; ++node) row_of[node] = kNodes;
    for (std::uint32_t r = 0; r < n; ++r) {
        row_of[free_node[r]] = r;
        for (std::uint32_t c = 0; c < n; ++c) aff[r][c] = a[free_node[r]][free_node[c]];
    }
    if (!invert(aff, s, n)) return false;

    for (std::uint32_t node = 0; node < kNodes; ++node) {
        for (std::uint32_t c = first_col; c < caps + 3; ++c) out.t[node][c] = 0.0;
        for (std::uint32_t c = 0; c < kPorts; ++c) out.ti[node][c] = 0.0;
        out.tl[node] = 0.0;
        if (is_supply[node]) out.t[node][one] = supply_v[node];
    }
    out.t[kInput][u] = 1.0;
    out.t[kFeedback][f] = 1.0;

    // What the held nodes push through the matrix into each free row.
    double rhs[kNodes][3];
    for (std::uint32_t r = 0; r < n; ++r) {
        const Node node = free_node[r];
        double held = 0.0;
        for (std::uint32_t h = kFirstFree; h < kNodes; ++h)
            if (is_supply[h]) held -= a[node][h] * supply_v[h];
        rhs[r][0] = -a[node][kInput];
        rhs[r][1] = -a[node][kFeedback];
        rhs[r][2] = held;
    }
    for (std::uint32_t r = 0; r < n; ++r) {
        // A history or a valve's current enters at one node and leaves at another.
        const auto between = [&](Node into, Node from) {
            const std::uint32_t i = row_of[into], o = row_of[from];
            return (i < n ? s[r][i] : 0.0) - (o < n ? s[r][o] : 0.0);
        };
        const Node node = free_node[r];
        for (std::uint32_t m = first_col; m < caps; ++m) out.t[node][m] = between(cap[m].a, cap[m].b);
        for (std::uint32_t c = 0; c < 3; ++c) {
            double acc = 0.0;
            for (std::uint32_t q = 0; q < n; ++q) acc += s[r][q] * rhs[q][c];
            out.t[node][caps + c] = acc;
        }
        // Currents are ordered (ip, ig) per valve and ports (vgk, vpk), so
        // current c leaves the node port c ^ 1 starts at, into the cathode.
        for (std::uint32_t c = 0; c < ports; ++c) out.ti[node][c] = between(neg[c], pos[c ^ 1u]);
        out.tl[node] = between(spec.output[0], kGround);
    }
    return true;
}

bool CircuitCell::Impl::build_matrices() noexcept {
    double a[kNodes][kNodes];
    stamp_resistive(a);
    for (std::uint32_t m = 0; m < caps; ++m) stamp(a, cap[m].a, cap[m].b, 2.0 * cap[m].farads * fs);
    Map map;
    if (!solve_map(a, 0, map)) return false;
    tangent.ready = false;
    const std::uint32_t u = caps, f = caps + 1, one = caps + 2;

    const auto front_row = [&](std::uint32_t row, const double* plus, const double* minus) {
        const auto at = [&](std::uint32_t c) { return minus != nullptr ? plus[c] - minus[c] : plus[c]; };
        for (std::uint32_t c = 0; c < caps; ++c) front_w[row][c] = at(c);
        front_w[row][caps] = at(one);
        front_u[row] = at(u);
        front_f[row] = at(f);
    };
    for (std::uint32_t p = 0; p < ports; ++p) {
        front_row(p, map.t[pos[p]], map.t[neg[p]]);
        for (std::uint32_t c = 0; c < ports; ++c) k[p][c] = map.ti[pos[p]][c] - map.ti[neg[p]][c];
    }
    for (std::uint32_t o = 0; o < spec.outputs; ++o) {
        front_row(ports + o, map.t[spec.output[o]], nullptr);
        for (std::uint32_t c = 0; c < ports; ++c) out_i[o][c] = map.ti[spec.output[o]][c];
    }
    double next_l[kNextRows] = {}, next_i[kNextRows][kPorts] = {};
    if (joined) {
        // The source's own node: what the parts on it take, less the histories
        // that push back, plus a grid's current when it is the grid.
        const std::uint32_t row = ports + spec.outputs;
        double take[kCols], push = 0.0;
        for (std::uint32_t c = 0; c < caps + 3; ++c) {
            take[c] = 0.0;
            for (std::uint32_t n = 0; n < kNodes; ++n) take[c] += a[kInput][n] * map.t[n][c];
        }
        for (std::uint32_t m = 0; m < caps; ++m) take[m] += (cap[m].b == kInput ? 1.0 : 0.0) - (cap[m].a == kInput ? 1.0 : 0.0);
        front_row(row, take, nullptr);
        for (std::uint32_t c = 0; c < ports; ++c) {
            in_i[c] = (pos[c ^ 1u] == kInput ? 1.0 : 0.0) - (neg[c] == kInput ? 1.0 : 0.0);
            for (std::uint32_t n = 0; n < kNodes; ++n) in_i[c] += a[kInput][n] * map.ti[n][c];
        }
        for (std::uint32_t n = 0; n < kNodes; ++n) push += a[kInput][n] * map.tl[n];
        for (std::uint32_t p = 0; p < ports; ++p) front_l[p] = map.tl[pos[p]] - map.tl[neg[p]];
        for (std::uint32_t o = 0; o < spec.outputs; ++o) front_l[ports + o] = map.tl[spec.output[o]];
        front_l[row] = push;
        for (std::uint32_t m = 0; m < caps; ++m)
            next_l[m] = 4.0 * cap[m].farads * fs * (map.tl[cap[m].a] - map.tl[cap[m].b]);
    }
    // Trapezoidal companion: J' = 2 gc (va - vb) - J, of (J, 1, u, f) and i.
    double j_next[kCaps][kCaps + 3];
    for (std::uint32_t m = 0; m < caps; ++m) {
        const double two = 4.0 * cap[m].farads * fs;
        const double *ta = map.t[cap[m].a], *tb = map.t[cap[m].b];
        for (std::uint32_t c = 0; c < caps; ++c) j_next[m][c] = two * (ta[c] - tb[c]) - (c == m ? 1.0 : 0.0);
        j_next[m][caps] = two * (ta[one] - tb[one]);
        j_next[m][caps + 1] = two * (ta[u] - tb[u]);
        j_next[m][caps + 2] = two * (ta[f] - tb[f]);
        for (std::uint32_t c = 0; c < ports; ++c) next_i[m][c] = two * (map.ti[cap[m].a][c] - map.ti[cap[m].b][c]);
    }
    // The next base is front_w of the next histories.
    const std::uint32_t known = next_cols - ports - (chained ? 1 : 0);
    for (std::uint32_t c = 0; c < known; ++c)
        for (std::uint32_t m = 0; m < caps; ++m) put(next_w, next_cols, m, c, j_next[m][c]);
    for (std::uint32_t r = 0; r < front_rows(); ++r) {
        for (std::uint32_t c = 0; c < known; ++c) {
            double acc = c == caps ? front_w[r][caps] : 0.0;
            for (std::uint32_t m = 0; m < caps; ++m) acc += front_w[r][m] * j_next[m][c];
            put(next_w, next_cols, caps + r, c, acc);
        }
        for (std::uint32_t c = 0; c < ports; ++c) {
            double acc = 0.0;
            for (std::uint32_t m = 0; m < caps; ++m) acc += front_w[r][m] * next_i[m][c];
            next_i[caps + r][c] = acc;
        }
        for (std::uint32_t m = 0; m < caps; ++m) next_l[caps + r] += front_w[r][m] * next_l[m];
    }
    take_load();
    // Drawn, so against what is pushed in.
    for (std::uint32_t r = 0; chained && r < caps + front_rows(); ++r) put(next_w, next_cols, r, known, -next_l[r]);
    for (std::uint32_t r = 0; r < caps + front_rows(); ++r)
        for (std::uint32_t c = 0; c < ports; ++c) put(next_w, next_cols, r, next_cols - ports + c, next_i[r][c]);
    return true;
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

// Damped Newton at DC, at most `steps` steps, from the voltages given.
bool CircuitCell::Impl::newton_dc(const double* p, const double (&kdc)[kPorts][kPorts], std::uint32_t steps,
                                  double* v) const noexcept {
    for (std::uint32_t it = 0; it < steps; ++it) {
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

// The capacitors open: fills `op` and `op_node`.
bool CircuitCell::Impl::solve_operating_point(bool first) noexcept {
    double a[kNodes][kNodes];
    stamp_resistive(a);
    Map dc;
    if (!solve_map(a, caps, dc)) return false;
    double p[kPorts] = {}, kdc[kPorts][kPorts] = {}, vmax = 0.0;
    for (std::uint32_t n = 0; n < kNodes; ++n)
        if (is_supply[n]) vmax = std::fmax(vmax, std::fabs(supply_v[n]));
    const std::uint32_t u = caps, one = caps + 2;
    for (std::uint32_t r = 0; r < ports; ++r) {
        p[r] = (dc.t[pos[r]][u] - dc.t[neg[r]][u]) * input_v + dc.t[pos[r]][one] - dc.t[neg[r]][one];
        for (std::uint32_t c = 0; c < ports; ++c) kdc[r][c] = dc.ti[pos[r]][c] - dc.ti[neg[r]][c];
    }
    if (chained) load_at_rest(dc, p, kdc);
    State s;
    if (ports > 0) {
        double v[kPorts] = {};
        for (std::uint32_t r = 0; r < ports; ++r) v[r] = !first ? op.v[r] : (r & 1) != 0 ? 0.5 * vmax : -1.0;
        bool ok = newton_dc(p, kdc, first ? kDcSteps : kDcStepsRt, v);
        if (!ok && first) {
            // Source stepping, when the direct start is too far.
            for (std::uint32_t r = 0; r < ports; ++r) v[r] = 0.0;
            for (int step = 1; step <= 20; ++step) {
                double scaled[kPorts];
                for (std::uint32_t r = 0; r < ports; ++r) scaled[r] = p[r] * (step / 20.0);
                ok = newton_dc(scaled, kdc, kDcSteps, v);
            }
        }
        if (!ok) return false;
        for (std::uint32_t r = 0; r < ports; ++r) s.v[r] = v[r];
        currents(v, s.i, s.ji);
        double m[kPorts][kPorts];
        jacobian(k, s.ji, m);  // the predictor uses the running circuit's K
        if (!invert(m, s.m, ports)) return false;
    }
    if (joined && !rest_draws(a, dc, kdc, s)) return false;
    for (std::uint32_t n = 0; n < kNodes; ++n) {
        double acc = dc.t[n][u] * input_v + dc.t[n][one] - dc.tl[n] * rest_load;
        for (std::uint32_t c = 0; c < ports; ++c) acc += dc.ti[n][c] * s.i[c];
        op_node[n] = acc;
    }
    for (std::uint32_t m = 0; m < caps; ++m)
        s.j[m] = 2.0 * cap[m].farads * fs * (op_node[cap[m].a] - op_node[cap[m].b]);
    refresh_base(s);
    op = s;
    op_stale = false;
    return true;
}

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

}  // namespace sonora::dsp

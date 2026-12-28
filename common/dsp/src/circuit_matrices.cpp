// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitCell's matrices: the parts list checked, then every node's voltage as
// a linear map of the capacitors' histories, the two inputs and the valves'
// currents (circuit_cell.cpp has the method). Run when a cell is prepared and
// when one of its pots moves, never per sample.
#include "circuit_cell_impl.h"

namespace sonora::dsp {

using namespace circuit_detail;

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

}  // namespace sonora::dsp

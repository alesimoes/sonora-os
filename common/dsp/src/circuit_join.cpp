// SPDX-License-Identifier: GPL-3.0-or-later
//
// How one CircuitCell loads another (circuit_chain.h). Everything in a cell is
// linear but its valves, so at the start of a sample, with the valves taken
// along their slopes, the current it draws from the plate before it is a
// straight line in that plate's voltage: its histories, Miller capacitance and
// grid current are in it. That line is one more branch across the output of
// the cell before, a rank-one change of its port resistances:
//
//   draw = amps + siemens * out,   out = open - r * draw
//
// This is one linearly implicit step of the whole chain's Newton iteration
// (as a Rosenbrock method takes; E. Hairer and G. Wanner, *Solving Ordinary
// Differential Equations II*, 1996, IV.7), where iterating the cells on each
// other's voltages would swing at a conducting grid.
#include <cmath>

#include "circuit_cell_impl.h"
#include "newton_inverse.h"

namespace sonora::dsp {

using namespace circuit_detail;

namespace {

// A valve this far off its tangent, in what its cell draws, gets a new one: a
// tenth of a millivolt on a plate of 50 kohm.
constexpr double kStrayAmps = 2e-9;

template <std::uint32_t P>
bool slopes(const double (&k)[kPorts][kPorts], const double* ji, double (&m)[kPorts][kPorts]) noexcept SONORA_RT {
    return newton_inverse(k, ji, m, std::integral_constant<std::uint32_t, P>{});
}
template <>
bool slopes<0>(const double (&)[kPorts][kPorts], const double*, double (&)[kPorts][kPorts]) noexcept SONORA_RT {
    return true;
}

}  // namespace

void CircuitCell::Impl::take_load() noexcept {
    load_share = 1.0 / (1.0 + front_l[ports] * load.siemens);
    const double steep = load_share * load.siemens;
    for (std::uint32_t r = 0; r < ports; ++r)
        for (std::uint32_t c = 0; c < ports; ++c) load_k[r][c] = k[r][c] - steep * front_l[r] * out_i[0][c];
}

// With i = held + Ji v and v = p + K i - l draw, every current is a row of
// numbers by p; so are the output and the draw from the source.
template <std::uint32_t P>
void CircuitCell::Impl::take_tangent(const double* v, const double* i, const double* ji) noexcept {
    Tangent& t = tangent;
    double m[kPorts][kPorts];
    t.ready = slopes<P>(k, ji, m);
    if (!t.ready) return;
    for (std::uint32_t g = 0; g < P; g += 2) {
        const double* s = ji + 3 * (g / 2);
        for (std::uint32_t n = 0; n < 3; ++n) t.ji[3 * (g / 2) + n] = s[n];
        t.held[g] = i[g] - s[0] * v[g] - s[1] * v[g + 1];
        t.held[g + 1] = i[g + 1] - s[2] * v[g];
    }
    const std::uint32_t in = P + spec.outputs;
    const auto straighten = [&](Straight& to, const double* by_i, std::uint32_t row, double* off) {
        double by_v[P + 1];
        for (std::uint32_t g = 0; g < P; g += 2) {
            const double* s = ji + 3 * (g / 2);
            by_v[g] = by_i[g] * s[0] + by_i[g + 1] * s[2];
            by_v[g + 1] = by_i[g] * s[1];
        }
        to.at = 0.0;
        to.by_u = front_u[row];
        to.by_draw = front_l[row];
        for (std::uint32_t c = 0; c < P; ++c) {
            double acc = 0.0;
            for (std::uint32_t r = 0; r < P; ++r) acc += by_v[r] * m[r][c];
            to.by_p[c] = acc;
            to.by_u += acc * front_u[c];
            to.by_draw += acc * front_l[c];
        }
        for (std::uint32_t c = 0; c < P; ++c) {
            off[c] = by_i[c];
            for (std::uint32_t r = 0; r < P; ++r) off[c] += to.by_p[r] * k[r][c];
            to.at += off[c] * t.held[c];
        }
    };
    straighten(t.out, out_i[0], P, t.off_out);
    straighten(t.draws, in_i, in, t.off);
    t.siemens = -1.0;
}

template <std::uint32_t P>
LoadLine CircuitCell::Impl::input_line(double feedback) noexcept {
    // Round a solve() of this sample when there has been one.
    const bool tried = trial.kind == Trial::Kind::Solved;
    const double *v = tried ? trial.v : past.v, *i = tried ? trial.i : past.i;
    Tangent& t = tangent;
    if (!t.ready || !((strayed >= 0.0 ? strayed : stray<P>(v, i)) <= kStrayAmps)) take_tangent<P>(v, i, tried ? trial.ji : past.ji);
    if (!t.ready) return {op_in.amps, op_in.siemens, false};
    if (t.siemens != load.siemens) {
        t.siemens = load.siemens;
        t.share = 1.0 / (1.0 + t.out.by_draw * load.siemens);
    }
    const std::uint32_t in = P + spec.outputs;
    double out = past.base[P] + front_f[P] * feedback + t.out.at;
    double draws = past.base[in] + front_f[in] * feedback + t.draws.at;
    for (std::uint32_t c = 0; c < P; ++c) {
        const double p = past.base[c] + front_f[c] * feedback;
        out += t.out.by_p[c] * p;
        draws += t.draws.by_p[c] * p;
    }
    const double through = t.draws.by_draw * t.share;
    const double amps = draws - through * (load.amps + load.siemens * out);
    const double siemens = t.draws.by_u - through * load.siemens * t.out.by_u;
    if (!std::isfinite(amps + siemens)) return {op_in.amps, op_in.siemens, false};
    return {amps, siemens, past.at_rest && load.still};
}

LoadLine CircuitCell::input_line(double feedback) noexcept {
    Impl& d = *p_;
    if (!d.ready || !d.joined) return {};
    return d.ports == 2 ? d.input_line<2>(feedback) : d.ports == 4 ? d.input_line<4>(feedback) : d.input_line<0>(feedback);
}

double CircuitCell::load_error(CircuitCell& next) const noexcept {
    Impl& n = *next.p_;
    if (n.trial.kind != Trial::Kind::Solved || !n.tangent.ready) return 0.0;
    const double amps = n.ports == 2   ? n.stray<2>(n.trial.v, n.trial.i)
                        : n.ports == 4 ? n.stray<4>(n.trial.v, n.trial.i)
                                       : 0.0;
    n.strayed = amps;
    return amps * std::fabs(p_->front_l[p_->ports]);
}

void CircuitCell::set_load(const LoadLine& line) noexcept {
    if (!p_->chained) return;
    const bool steeper = line.siemens != p_->load.siemens;
    p_->load = line;
    if (steeper) p_->take_load();
}

LoadLine CircuitCell::rest_line() const noexcept { return p_->op_in; }

bool CircuitCell::set_rest_load(const LoadLine& line) noexcept {
    // Under this the plate moves by the operating point's own error.
    constexpr double kSameAmps = 1e-13;
    Impl& d = *p_;
    if (!d.ready || !d.chained || !std::isfinite(line.amps + line.siemens)) return false;
    const double drawn = line.amps + line.siemens * d.op_node[d.spec.output[0]];
    if (std::fabs(drawn - d.rest_load) <= kSameAmps) return false;
    d.rest_line = line;
    if (d.past.at_rest) d.settle();
    else d.op_stale = true;
    return true;
}

// take_load() for the operating point.
void CircuitCell::Impl::load_at_rest(const Map& dc, double* p, double (&kdc)[kPorts][kPorts]) const noexcept {
    const Node out = spec.output[0];
    const double steep = rest_line.siemens / (1.0 + dc.tl[out] * rest_line.siemens);
    const double open = dc.t[out][caps] * input_v + dc.t[out][caps + 2];
    const double drawn = steep * open + rest_line.amps / (1.0 + dc.tl[out] * rest_line.siemens);
    for (std::uint32_t r = 0; r < ports; ++r) {
        const double l = dc.tl[pos[r]] - dc.tl[neg[r]];
        p[r] -= l * drawn;
        for (std::uint32_t c = 0; c < ports; ++c) kdc[r][c] -= steep * l * dc.ti[out][c];
    }
}

bool CircuitCell::Impl::rest_draws(const double (&a)[kNodes][kNodes], const Map& dc,
                                   const double (&kdc)[kPorts][kPorts], const State& s) noexcept {
    const Node out = spec.output[0];
    const std::uint32_t u = caps, one = caps + 2;
    const double steep = rest_line.siemens / (1.0 + dc.tl[out] * rest_line.siemens);
    double di[kPorts] = {}, dv[kPorts] = {}, m[kPorts][kPorts];
    if (ports > 0) {
        double j[kPorts][kPorts];
        jacobian(kdc, s.ji, j);
        if (!invert(j, m, ports)) return false;
    }
    for (std::uint32_t r = 0; r < ports; ++r)
        for (std::uint32_t c = 0; c < ports; ++c)
            dv[r] += m[r][c] * (dc.t[pos[c]][u] - dc.t[neg[c]][u] -
                                (dc.tl[pos[c]] - dc.tl[neg[c]]) * steep * dc.t[out][u]);
    for (std::uint32_t g = 0; g < ports; g += 2) {
        const double* ji = s.ji + 3 * (g / 2);
        di[g] = ji[0] * dv[g] + ji[1] * dv[g + 1];
        di[g + 1] = ji[2] * dv[g];
    }
    double open = dc.t[out][u] * input_v + dc.t[out][one], dopen = dc.t[out][u];
    for (std::uint32_t c = 0; c < ports; ++c) {
        open += dc.ti[out][c] * s.i[c];
        dopen += dc.ti[out][c] * di[c];
    }
    rest_load = steep * open + rest_line.amps / (1.0 + dc.tl[out] * rest_line.siemens);
    double amps = 0.0, siemens = 0.0;
    for (std::uint32_t n = 0; n < kNodes; ++n) {
        double v = dc.t[n][u] * input_v + dc.t[n][one] - dc.tl[n] * rest_load, by_u = dc.t[n][u] - dc.tl[n] * steep * dopen;
        for (std::uint32_t c = 0; c < ports; ++c) {
            v += dc.ti[n][c] * s.i[c];
            by_u += dc.ti[n][c] * di[c];
        }
        amps += a[kInput][n] * v;
        siemens += a[kInput][n] * by_u;
    }
    for (std::uint32_t c = 0; c < ports; ++c) {
        const double takes = (pos[c ^ 1u] == kInput ? 1.0 : 0.0) - (neg[c] == kInput ? 1.0 : 0.0);
        amps += takes * s.i[c];
        siemens += takes * di[c];
    }
    op_in = {amps - siemens * input_v, siemens, true};
    return true;
}

}  // namespace sonora::dsp

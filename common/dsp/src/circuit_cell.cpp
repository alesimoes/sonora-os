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
// What a sample costs: solve() starts from what the histories already give the
// ports and outputs (State::base), so a loop's passes pay only for the valves;
// commit() moves the histories, once.
#include <algorithm>
#include <cstring>
#include <type_traits>

#include "circuit_cell_impl.h"
#include "newton_inverse.h"

namespace sonora::dsp {

using namespace circuit_detail;

namespace {

constexpr double kMaxStepV = 1000.0;
// How far into grid current a step may go at once.
constexpr double kGridStepV = 1.0;
// Far outside anything a cell reaches; only keeps the arithmetic bounded.
constexpr double kMaxInputV = 2000.0;
constexpr double kMaxPortV = 1e4;
// After a step this small Newton's quadratic error is about 1e-6 V at the
// grid; the plate moves some 100 times the grid (triode_solve.h).
constexpr double kGridTolV = 1e-3, kPlateTolV = 0.1;
// How far a loop's step may carry a grid along the valves' slopes.
constexpr double kReachV = 15.0;
// Steps a loop's feedback and its valves take together before the feedback
// waits for them, and how near they are then to be.
constexpr std::uint32_t kPatience = 7;
constexpr double kSettledGridV = 0.05, kSettledPlateV = 5.0;
// The path's voltage and the feedback, when each was found with the other still.
constexpr double kAgreeV = 0.05;
// Under this the loop round a cell at rest is the solvers' last bits.
constexpr double kSilentFeedbackV = 1e-4;

template <std::uint32_t P>
bool settled(const double* d) noexcept SONORA_RT {
    bool ok = true;
    for (std::uint32_t r = 0; r < P; ++r) ok = ok && std::fabs(d[r]) < ((r & 1) != 0 ? kSettledPlateV : kSettledGridV);
    return ok;
}

bool same_law(const TriodeDevice& a, const TriodeDevice& b) noexcept {
    return a.g == b.g && a.mu == b.mu && a.gamma == b.gamma && a.c == b.c && a.gg == b.gg && a.xi == b.xi &&
           a.cg == b.cg && a.ig0 == b.ig0;
}

std::shared_ptr<const Valve> table_for(ValveTables::Impl& tables, const TriodeDevice& d) {
    for (const auto& v : tables.valve)
        if (same_law(v->device, d)) return v;
    tables.valve.push_back(std::make_shared<const Valve>(d));
    return tables.valve.back();
}

}  // namespace

void CircuitCell::Impl::refresh_base(State& s) const noexcept {
    for (std::uint32_t r = 0; r < front_rows(); ++r) {
        double acc = front_w[r][caps];
        for (std::uint32_t m = 0; m < caps; ++m) acc += front_w[r][m] * s.j[m];
        s.base[r] = acc;
    }
}

// Back to the operating point. When a pot has moved since that was solved, it
// is not this circuit's rest: play on from it instead of holding it.
void CircuitCell::Impl::rest() noexcept {
    past = op;
    past.at_rest = !op_stale;
    if (op_stale) refresh_base(past);
}

// The circuit has changed and nothing has been played: go to its new rest.
void CircuitCell::Impl::settle() noexcept {
    op_stale = true;
    solve_operating_point(false);
    rest();
    trial.kind = Trial::Kind::None;
}

// The loop within one Newton step: with d the step at the feedback p was made
// for, the outputs are straight lines in the feedback. Moves p and d to where
// the path meets them. False when it is not finite.
template <std::uint32_t P>
bool CircuitCell::Impl::close_loop(const double* i, const double* ji, FeedbackPath& path, double* p,
                                   double* d) noexcept {
    double by_f[P], now[P], di[P];  // the ports, and the currents, by the feedback
    for (std::uint32_t r = 0; r < P; ++r) {
        double acc = 0.0;
        for (std::uint32_t c = 0; c < P; ++c) acc += trial.m[r][c] * front_f[c];
        by_f[r] = acc;
    }
    for (std::uint32_t g = 0; g < P; g += 2) {
        const double* s = ji + 3 * (g / 2);
        now[g] = i[g] + s[0] * d[g] + s[1] * d[g + 1];
        now[g + 1] = i[g + 1] + s[2] * d[g];
        di[g] = s[0] * by_f[g] + s[1] * by_f[g + 1];
        di[g + 1] = s[2] * by_f[g];
    }
    double at[kMaxOutputs], slope[kMaxOutputs];
    for (std::uint32_t o = 0; o < spec.outputs; ++o) {
        at[o] = p[P + o];
        slope[o] = front_f[P + o];
        for (std::uint32_t c = 0; c < P; ++c) {
            at[o] += out_i[o][c] * now[c];
            slope[o] += out_i[o][c] * di[c];
        }
    }
    double steepest = 1e-6;
    for (std::uint32_t g = 0; g < P; g += 2) steepest = std::max(steepest, std::fabs(by_f[g]));
    const double reach = kReachV / steepest;
    const double small = kGridTolV / steepest;
    double want = 0.0;
    if (!trial.search.sure) {
        want = path.close(at, slope, trial.f, reach) - trial.f;
        trial.met = true;
    } else {
        // The outputs held still: what the path then gives is one value, which
        // moves with f without a jump, whatever the loop does.
        const double off = path.close(at, slope, trial.f, 0.0) - trial.f;
        const double fall = 1.0 - path.gain(slope);
        want = fall > 1.0 ? off / fall : off;
        trial.met = std::fabs(off) <= kAgreeV;
    }
    if (!std::isfinite(want)) return false;
    const double by = trial.search.step(trial.f, want, small);
    const double held = trial.search.sure ? clamp(by, -4.0 * reach, 4.0 * reach) : clamp(by, -reach, reach);
    trial.met = trial.met && by == want;
    trial.f += by;
    for (std::uint32_t r = 0; r < P; ++r) d[r] += held * by_f[r];
    for (std::uint32_t r = 0; r < P + spec.outputs; ++r) p[r] += by * front_f[r];
    return true;
}

// Where Newton starts: one step from the last solution with its own Jacobian.
template <std::uint32_t P>
void CircuitCell::Impl::predict(const double (&kk)[kPorts][kPorts], const double* p, double* v) const noexcept {
    double r0[P];
    for (std::uint32_t r = 0; r < P; ++r) {
        double acc = p[r] - past.v[r];
        for (std::uint32_t c = 0; c < P; ++c) acc += kk[r][c] * past.i[c];
        r0[r] = acc;
    }
    for (std::uint32_t r = 0; r < P; ++r) {
        double acc = past.v[r];
        for (std::uint32_t c = 0; c < P; ++c) acc += past.m[r][c] * r0[c];
        v[r] = acc;
    }
    // Across a change of regime that Jacobian is the wrong one (from cut-off
    // it sees nothing to hold the grid; triode_solve.h). Start no further
    // into grid current than +1 V, nor lower on a plate than 10 V, unless
    // the valve was already there.
    for (std::uint32_t r = 0; r < P; r += 2) {
        v[r] = std::min(v[r], std::max(kGridStepV, past.v[r]));
        v[r + 1] = std::max(v[r + 1], std::min(10.0, past.v[r + 1]));
    }
}

template <std::uint32_t P>
double CircuitCell::Impl::stray_ahead(double u, double f) const noexcept {
    double p[P + 1], v[P + 1], i[P + 1], ji[3 * kMaxTriodes];
    for (std::uint32_t r = 0; r < P; ++r) p[r] = past.base[r] + front_u[r] * u + front_f[r] * f;
    predict<P>(k, p, v);
    currents(v, i, ji);
    return stray<P>(v, i);
}

double CircuitCell::load_error_ahead(const CircuitCell& next, double input, double feedback) const noexcept {
    const Impl& n = *next.p_;
    if (!n.tangent.ready || n.ports == 0) return 0.0;
    const double amps = n.ports == 2 ? n.stray_ahead<2>(input, feedback) : n.stray_ahead<4>(input, feedback);
    return amps * std::fabs(p_->front_l[p_->ports]);
}

// The ports' voltages for what the linear part gives them, p; into `trial`.
// kk: the ports' resistances, with the next cell on the output when there is one.
// With a path, p follows the feedback as the solve finds it.
template <>
bool CircuitCell::Impl::newton<0>(const double (&)[kPorts][kPorts], double*,
                                  FeedbackPath*) noexcept SONORA_RT {
    return true;
}

template <std::uint32_t P>
bool CircuitCell::Impl::newton(const double (&kk)[kPorts][kPorts], double* p, FeedbackPath* path) noexcept {
    // A chain's second try of a sample starts from the first.
    const bool again = joined && trial.kind == Trial::Kind::Solved;
    double v[P], i[P], ji[3 * kMaxTriodes] = {};
    if (again) {
        for (std::uint32_t r = 0; r < P; ++r) v[r] = trial.v[r];
    } else {
        predict<P>(kk, p, v);
    }
    const std::uint32_t bound = path != nullptr ? CircuitCell::kMaxLoopIterations : CircuitCell::kMaxIterations;
    std::uint32_t it = 0;
    bool converged = false;
    while (!converged && it < bound) {
        ++it;
        currents(v, i, ji);
        double res[P], d[P], big = 0.0;
        for (std::uint32_t r = 0; r < P; ++r) {
            double acc = p[r] - v[r];
            for (std::uint32_t c = 0; c < P; ++c) acc += kk[r][c] * i[c];
            res[r] = acc;
        }
        if (!newton_inverse(kk, ji, trial.m, std::integral_constant<std::uint32_t, P>{})) break;
        for (std::uint32_t r = 0; r < P; ++r) {
            double acc = 0.0;
            for (std::uint32_t c = 0; c < P; ++c) acc += trial.m[r][c] * res[c];
            d[r] = acc;
        }
        if (path != nullptr) {
            // In step with the valves while that works. Where it does not, the
            // feedback waits for them: only then does its search see the
            // loop's real sign.
            if (it == kPatience) {
                trial.search = LoopSearch{};
                trial.search.sure = true;
            }
            if (it < kPatience || settled<P>(d)) {
                if (!close_loop<P>(i, ji, *path, p, d)) break;
            } else {
                trial.met = false;
            }
        }
        converged = trial.met;
        for (std::uint32_t r = 0; r < P; ++r) {
            big = std::max(big, std::fabs(d[r]));
            converged = converged && std::fabs(d[r]) < ((r & 1) != 0 ? kPlateTolV : kGridTolV);
        }
        // Against an absurd Jacobian only (triode_solve.h: not damping).
        const double scale = big > kMaxStepV ? kMaxStepV / big : 1.0;
        for (std::uint32_t r = 0; r < P; ++r) d[r] *= scale;
        // Cut-off knows nothing of what lies above it: from there a follower
        // would be thrown far into grid current, back below cut-off, and round
        // again until the bound. No step out of it passes 0 V.
        if (path == nullptr) {
            for (std::uint32_t g = 0; g < P; g += 2) d[g] = std::min(d[g], std::max(0.0, v[g] + kGridStepV) - v[g]);
        } else {
            // Two valves on one cathode: the whole step is held back, or the
            // plates run away from grids that did not follow.
            double part = 1.0;
            for (std::uint32_t g = 0; g < P; g += 2) {
                const double most = std::max(0.0, v[g] + kGridStepV) - v[g];
                if (d[g] > most) part = std::min(part, most / d[g]);
            }
            converged = converged && part == 1.0;
            for (std::uint32_t r = 0; r < P; ++r) d[r] *= part;
        }
        for (std::uint32_t r = 0; r < P; ++r) v[r] += d[r];
        // The currents at the new point, to first order.
        for (std::uint32_t g = 0; g < P; g += 2) {
            const double* s = ji + 3 * (g / 2);
            i[g] += s[0] * d[g] + s[1] * d[g + 1];
            i[g + 1] += s[2] * d[g];
        }
    }
    last_iter = it;
    if (it > max_iter) max_iter = it;
    // A loop that ran out of steps goes on from the last one.
    trial.agreed = converged;
    if (path != nullptr) converged = it == bound || converged;
    for (std::uint32_t r = 0; r < P; ++r) {
        converged = converged && std::fabs(v[r]) <= kMaxPortV && std::isfinite(i[r]);
        trial.v[r] = v[r];
        trial.i[r] = i[r];
    }
    for (std::uint32_t c = 0; c < 3 * kMaxTriodes; ++c) trial.ji[c] = ji[c];
    return converged;
}

void CircuitCell::Impl::solve_sample(double input, double feedback, FeedbackPath* path, double* out) noexcept {
    const double u = std::isfinite(input) ? clamp(input, -kMaxInputV, kMaxInputV) : input_v;
    const double f = std::isfinite(feedback) ? clamp(feedback, -kMaxInputV, kMaxInputV) : 0.0;
    strayed = -1.0;
    trial.u = u;
    trial.f = f;

    trial.agreed = trial.met = true;
    trial.search = LoopSearch{};
    last_iter = 0;

    // Silence at rest is rest, to the bit: the operating point is only as
    // exact as its own solve, and a host's preroll must not move the state.
    if (past.at_rest && load.still && u == input_v && f == 0.0) {
        for (std::uint32_t o = 0; o < spec.outputs; ++o) out[o] = op_node[spec.output[o]];
        constexpr double kHeld[kMaxOutputs] = {};
        if (path == nullptr || std::fabs(path->close(out, kHeld, 0.0, 0.0)) <= kSilentFeedbackV) {
            trial.kind = Trial::Kind::Rest;
            trial.drawn = rest_load;
            for (std::uint32_t r = 0; r < 3 * kMaxTriodes; ++r) trial.ji[r] = past.ji[r];
            for (std::uint32_t r = 0; r < kPorts; ++r)
                for (std::uint32_t c = 0; c < kPorts; ++c) trial.m[r][c] = past.m[r][c];
            return;
        }
    }

    const bool sane = ports == 2 ? solve_ports<2>(path, out) : ports == 4 ? solve_ports<4>(path, out)
                                                                         : solve_ports<0>(path, out);
    trial.kind = sane ? Trial::Kind::Solved : Trial::Kind::Failed;
    if (!sane)
        for (std::uint32_t o = 0; o < spec.outputs; ++o) out[o] = op_node[spec.output[o]];
}

// For trial.u and trial.f. False when there is no finite answer.
template <std::uint32_t P>
bool CircuitCell::Impl::solve_ports(FeedbackPath* path, double* out) noexcept {
    const std::uint32_t outputs = spec.outputs;
    const double u = trial.u, f = trial.f;
    double p[P + kMaxOutputs];
    for (std::uint32_t r = 0; r < P + kMaxOutputs; ++r) p[r] = past.base[r] + front_u[r] * u + front_f[r] * f;
    if (!chained) {
        const bool converged = newton<P>(k, p, path);
        bool sane = converged;
        for (std::uint32_t o = 0; o < outputs; ++o) {
            double acc = p[P + o];
            for (std::uint32_t c = 0; c < P; ++c) acc += out_i[o][c] * trial.i[c];
            out[o] = acc;
            sane = sane && std::isfinite(acc);
        }
        return sane;
    }
    // The load is one more branch across the output: a rank-one change of the
    // ports' resistances (circuit_join.cpp).
    const double drawn = load_share * (load.amps + load.siemens * p[P]);
    for (std::uint32_t r = 0; r < P; ++r) p[r] -= front_l[r] * drawn;
    const bool converged = newton<P>(load_k, p, nullptr);
    double open = p[P];
    for (std::uint32_t c = 0; c < P; ++c) open += out_i[0][c] * trial.i[c];
    out[0] = load_share * (open - front_l[P] * load.amps);
    trial.drawn = load.amps + load.siemens * out[0];
    return converged && std::isfinite(out[0]);
}

// The histories of the next sample, from a trial that was solved.
template <std::uint32_t P>
void CircuitCell::Impl::advance() noexcept {
    double x[kNextCols];
    for (std::uint32_t m = 0; m < caps; ++m) x[m] = past.j[m];
    double* known = x + caps;
    *known++ = 1.0;
    *known++ = trial.u;
    if (reads_feedback) *known++ = trial.f;
    if (chained) *known++ = trial.drawn;
    for (std::uint32_t c = 0; c < P; ++c) known[c] = trial.i[c];
    double y[kNextRows];
    const std::uint32_t rows = caps + front_rows();
    multiply(next_w, rows, next_cols, x, y);
    double sum = 0.0;
    for (std::uint32_t r = 0; r < rows; ++r) sum += std::fabs(y[r]);
    if (!std::isfinite(sum)) {
        ++restart_count;
        rest();
        return;
    }
    for (std::uint32_t m = 0; m < caps; ++m) past.j[m] = y[m];
    for (std::uint32_t r = caps; r < rows; ++r) past.base[r - caps] = y[r];
    for (std::uint32_t r = 0; r < P; ++r) {
        past.v[r] = trial.v[r];
        past.i[r] = trial.i[r];
        for (std::uint32_t c = 0; c < P; ++c) past.m[r][c] = trial.m[r][c];
    }
    for (std::uint32_t c = 0; c < 3 * (P / 2); ++c) past.ji[c] = trial.ji[c];
    past.at_rest = false;
}

ValveTables::ValveTables() : p_(std::make_unique<Impl>()) {}
ValveTables::~ValveTables() = default;

CircuitCell::CircuitCell() : p_(std::make_unique<Impl>()) {}
CircuitCell::~CircuitCell() = default;
CircuitCell::CircuitCell(CircuitCell&&) noexcept = default;
CircuitCell& CircuitCell::operator=(CircuitCell&&) noexcept = default;

bool CircuitCell::prepare(const CircuitSpec& spec, double sample_rate, double input_v, const double* controls,
                          std::uint32_t control_count, const char** error, ValveTables* tables, Place place) {
    Impl& d = *p_;
    d.ready = false;
    d.joined = place != Place::Alone;
    d.chained = place == Place::Chained;
    d.load = d.rest_line = d.op_in = LoadLine{};
    d.rest_load = 0.0;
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
    ValveTables own;
    for (std::uint32_t t = 0; t < d.spec.triodes; ++t)
        d.valve[t] = table_for(*(tables != nullptr ? tables : &own)->p_, d.spec.triode[t].device);
    if (!d.build_matrices() || !d.solve_operating_point(true)) return fail("there is no operating point");
    d.restart_count = 0;
    d.ready = true;
    reset();
    return true;
}

void CircuitCell::reset() noexcept {
    Impl& d = *p_;
    if (!d.ready) return;
    if (d.op_stale) d.solve_operating_point(false);
    d.rest();
    d.trial.kind = Trial::Kind::None;
    d.tangent.ready = false;
    d.strayed = -1.0;
    d.max_iter = 0;
}

void CircuitCell::set_rest_input(double input_v) noexcept {
    Impl& d = *p_;
    if (!d.ready || !std::isfinite(input_v) || input_v == d.input_v) return;
    d.input_v = input_v;
    if (d.past.at_rest) d.settle();
    else d.op_stale = true;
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
    if (d.past.at_rest) {
        d.settle();
    } else {
        d.op_stale = true;
        d.refresh_base(d.past);
    }
}

void CircuitCell::solve(double input, double feedback, double* out) noexcept {
    if (!p_->ready) {
        out[0] = 0.0;
        return;
    }
    p_->solve_sample(input, feedback, nullptr, out);
}

bool CircuitCell::solve_loop(double input, double guess, FeedbackPath& path, double* out) noexcept {
    if (!p_->ready) {
        out[0] = 0.0;
        return false;
    }
    p_->solve_sample(input, guess, &path, out);
    return p_->trial.agreed;
}

std::uint32_t CircuitCell::last_iterations() const noexcept { return p_->last_iter; }

void CircuitCell::commit() noexcept {
    Impl& d = *p_;
    const Trial::Kind kind = d.trial.kind;
    d.trial.kind = Trial::Kind::None;
    if (kind == Trial::Kind::Solved) {
        if (d.ports == 2) d.advance<2>();
        else if (d.ports == 4) d.advance<4>();
        else d.advance<0>();
    } else if (kind == Trial::Kind::Failed) {
        // Left in place, a state Newton could not hold feeds the histories.
        ++d.restart_count;
        d.rest();
    }
}

double CircuitCell::feedback_slope(std::uint32_t output) const noexcept {
    const Impl& d = *p_;
    if (!d.ready || output >= d.spec.outputs || d.trial.kind == Trial::Kind::Failed) return 0.0;
    // dv/df = (I - K Ji)^-1 dp/df; di/df = Ji dv/df.
    double dv[kPorts] = {};
    for (std::uint32_t r = 0; r < d.ports; ++r)
        for (std::uint32_t c = 0; c < d.ports; ++c) dv[r] += d.trial.m[r][c] * d.front_f[c];
    double slope = d.front_f[d.ports + output];
    for (std::uint32_t g = 0; g < d.ports; g += 2) {
        const double* ji = d.trial.ji + 3 * (g / 2);
        slope += d.out_i[output][g] * (ji[0] * dv[g] + ji[1] * dv[g + 1]);
        slope += d.out_i[output][g + 1] * (ji[2] * dv[g]);
    }
    return slope;
}

bool CircuitCell::at_rest() const noexcept { return p_->past.at_rest; }

double CircuitCell::rest_voltage(Node n) const noexcept { return n < kNodes ? p_->op_node[n] : 0.0; }

std::uint32_t CircuitCell::max_iterations_seen() const noexcept { return p_->max_iter; }
std::uint64_t CircuitCell::restarts() const noexcept { return p_->restart_count; }

void CircuitCell::copy_state(const CircuitCell& from) noexcept {
    Impl& d = *p_;
    const Impl& s = *from.p_;
    const auto copy = [](auto& to, const auto& of, std::uint32_t used) {
        for (std::uint32_t n = 0; n < used; ++n) to[n] = of[n];
    };
    d.input_v = s.input_v;
    copy(d.controls, s.controls, kMaxControls);
    std::memcpy(d.k, s.k, sizeof d.k);
    std::memcpy(d.out_i, s.out_i, sizeof d.out_i);
    copy(d.front_u, s.front_u, kFrontRows);
    copy(d.front_f, s.front_f, kFrontRows);
    std::memcpy(d.front_w, s.front_w, sizeof d.front_w);
    d.load = s.load;
    d.rest_line = s.rest_line;
    d.rest_load = s.rest_load;
    d.op_in = s.op_in;
    copy(d.front_l, s.front_l, kFrontRows);
    copy(d.in_i, s.in_i, kPorts);
    const std::uint32_t rows = s.caps + s.front_rows();
    copy(d.next_w, s.next_w, banded(rows) * s.next_cols);
    copy(d.op_node, s.op_node, kNodes);
    d.op = s.op;
    d.op_stale = s.op_stale;
    d.past = s.past;
    d.tangent = s.tangent;
    d.take_load();
    d.trial = s.trial;
    d.strayed = s.strayed;
}

}  // namespace sonora::dsp

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plays a CircuitSpec sample by sample (ADR-0417 section 2). The method is
// triode.h's, for any small circuit instead of one: modified nodal analysis,
// trapezoidal capacitors, reduced to the voltages at the valves' ports, and a
// bounded Newton solve of those (none for a cell with no valve).
//
// Where a chain is cut into cells. A cell starts at the plate (or follower
// cathode) before it, taken as an ideal source, and ends at its own plate:
//
//   [previous plate] --coupling network, pots, grid--> valve --> [plate]
//                                                                  |
//                                      a copy of the next cell's network,
//                                      with its valve taken out, as the load
//
// So grid current charges the right capacitor (blocking) and each plate sees
// what it drives. What the copy leaves out: the next valve itself, its Miller
// capacitance and its grid's current pulling the previous plate. Over a preamp
// that was up to 2 dB of treble and 31 dB of a harmonic, so a chain
// (circuit_chain.h) leaves the copy out instead, and the next cell says what it
// draws (LoadLine). The copy serves a cell played alone. A direct-coupled pair
// (gain stage and follower, the two halves of an inverter) shares one cell.
//
// Not anti-aliased: run it oversampled. Time per sample is bounded:
// kMaxIterations, then a restart from the operating point, counted.
#pragma once

#include <complex>
#include <cstdint>
#include <memory>

#include "sonora/dsp/circuit.h"
#include "sonora/rt.h"

namespace sonora::dsp {

// The valves' laws as tables, built by prepare() and read-only after it: cells
// given the same one hold a single copy of each device's between them, instead
// of 170 KB a valve. It may go away before the cells do. Not real-time.
class ValveTables {
public:
    ValveTables();
    ~ValveTables();
    struct Impl;

private:
    friend class CircuitCell;
    std::unique_ptr<Impl> p_;
};

// What stands between a cell's outputs and its feedback node.
class FeedbackPath {
public:
    // The feedback voltage that this path and the cell agree on, the cell
    // taken as straight: its outputs are `out` with the feedback at `at`, and
    // move `slope` volts per volt of it, up to `reach` volts either side; past
    // that its valves are bent beyond use and the outputs are taken to stand.
    virtual double close(const double* out, const double* slope, double at, double reach) noexcept SONORA_RT = 0;
    // d(feedback) / d(at) through the path alone, at the last close().
    virtual double gain(const double* slope) const noexcept SONORA_RT = 0;

protected:
    ~FeedbackPath() = default;
};

// What a cell draws from the node that feeds it, straight in that node's
// voltage: amps + siemens * v.
struct LoadLine {
    double amps = 0.0, siemens = 0.0;
    bool still = true;  // the cell is at rest, and draws what it does there
};

class CircuitCell {
public:
    // Alone: with the copy of the next network. Chained: without it, set_load()
    // before each solve(). Last: the end of a chain, its load its own.
    enum class Place : std::uint8_t { Alone, Chained, Last };

    static constexpr std::uint32_t kMaxIterations = 12;
    // With a loop closed round it: the feedback has to be found as well. The
    // four solves of kMaxIterations a loop iterated from outside would allow.
    static constexpr std::uint32_t kMaxLoopIterations = 4 * kMaxIterations;
    static constexpr std::uint32_t kMaxControls = 32;

    CircuitCell();
    ~CircuitCell();
    CircuitCell(CircuitCell&&) noexcept;
    CircuitCell& operator=(CircuitCell&&) noexcept;

    // Not real-time. `input_v`: the source's voltage at rest, the previous
    // cell's operating point. `controls`: positions, 0 to 1, of every control
    // the parts name. False: a node floats, a part names a node or a control
    // out of range, or there is no operating point; `error` then says which.
    bool prepare(const CircuitSpec& spec, double sample_rate, double input_v, const double* controls,
                 std::uint32_t control_count, const char** error, ValveTables* tables = nullptr,
                 Place place = Place::Alone);
    void reset() noexcept SONORA_RT;

    // New pot positions: rebuilds the matrices of a cell that has a moved pot,
    // in bounded time, and returns at once for any other. Capacitors keep
    // their charge, so a turning knob does not click. At control rate. A cell
    // at rest goes to its new operating point; if that is not found within the
    // bound it plays on from the old one.
    void set_controls(const double* controls) noexcept SONORA_RT;

    // The source's voltage at rest has moved, because a pot before it did. A
    // cell that has played nothing goes to its new operating point; one that is
    // playing keeps its charge, and reset() takes it there. Down a chain, in
    // order: this, then reset(), then rest_voltage() for the next.
    void set_rest_input(double input_v) noexcept SONORA_RT;
    // In a chain. The line of the next sample's draw, its valves taken along
    // their slopes from the last solve(); exact in everything else, so what is
    // left is the bend of a valve within one sample. The chain asks from its end.
    LoadLine input_line(double feedback) noexcept SONORA_RT;
    // How far the output would move, in volts, if `next` drew at this sample's
    // solve() what it does draw instead of what its line said.
    double load_error(CircuitCell& next) const noexcept SONORA_RT;
    // The same of a `next` not yet solved, from where its solve would start.
    double load_error_ahead(const CircuitCell& next, double input, double feedback) const noexcept SONORA_RT;
    void set_load(const LoadLine& line) noexcept SONORA_RT;
    // The same at the operating point, the capacitors open.
    LoadLine rest_line() const noexcept SONORA_RT;
    // As set_rest_input(), for what the next cell draws at rest. False when it
    // draws what it did.
    bool set_rest_load(const LoadLine& line) noexcept SONORA_RT;

    // Nothing but silence since the operating point.
    bool at_rest() const noexcept SONORA_RT;

    // One sample. solve() finds the outputs for an input and a feedback
    // voltage and changes no state; commit() makes the last solve() the past.
    // A loop round several cells solves them until it agrees, then commits.
    void solve(double input, double feedback, double* out) noexcept SONORA_RT;
    void commit() noexcept SONORA_RT;
    // d(output) / d(feedback) at the last solve(): the loop's Newton step.
    double feedback_slope(std::uint32_t output) const noexcept SONORA_RT;
    // One sample with a loop closed round the cell: `path` turns the outputs
    // into the feedback voltage, inside the same Newton solve, so the loop
    // agrees when the valves do and there is nothing to iterate outside.
    // `guess`: where the feedback is expected. False when
    // kMaxLoopIterations did not suffice; the last step is then taken as it is.
    bool solve_loop(double input, double guess, FeedbackPath& path, double* out) noexcept SONORA_RT;
    std::uint32_t last_iterations() const noexcept SONORA_RT;

    double rest_voltage(Node n) const noexcept SONORA_RT;  // the operating point
    // Linearised at the operating point, continuous time. Not real-time.
    std::complex<double> small_signal(double hz, std::uint32_t output) const;

    std::uint32_t max_iterations_seen() const noexcept;
    std::uint64_t restarts() const noexcept;

    // The state of `from` with its pots' positions, bit for bit; both prepared
    // from the same spec.
    void copy_state(const CircuitCell& from) noexcept SONORA_RT;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace sonora::dsp

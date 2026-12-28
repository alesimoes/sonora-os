// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/circuit_chain.h"

#include <cmath>

namespace sonora::dsp {

namespace {

// Of the resting point: a plate's rest moves the next cell's, and what that one
// draws moves the plate's. Behind a coupling capacitor nothing is drawn at
// rest, and the first pass is the last.
constexpr std::uint32_t kPasses = 40, kPassesRt = 4;
// A valve that bends within the sample, a grid starting to conduct, makes its
// cell's line wrong; past this on the plate before it the sample is done again
// with the lines as the first try found them.
constexpr double kBentV = 0.1;
// The last cell is looked at only when what drives it has moved this much:
// under that its valves do not bend.
constexpr double kDrivenV = 1.0;

}  // namespace

bool CircuitChain::prepare(const CircuitSpec* cell, std::uint32_t cells, const CircuitSpec& last, double sample_rate,
                           const double* controls, std::uint32_t control_count, const char** error,
                           ValveTables* tables) {
    count_ = 0;
    if (cells >= kMaxCells) {
        if (error != nullptr) *error = "too many cells in a chain";
        return false;
    }
    double rest = 0.0;
    for (std::uint32_t n = 0; n <= cells; ++n) {
        const CircuitSpec& spec = n < cells ? cell[n] : last;
        const auto place = n < cells ? CircuitCell::Place::Chained : CircuitCell::Place::Last;
        if (!cell_[n].prepare(spec, sample_rate, rest, controls, control_count, error, tables, place)) return false;
        out_[n] = spec.output[0];
        rest = cell_[n].rest_voltage(out_[n]);
    }
    count_ = cells;
    settle(true, kPasses);
    return true;
}

// Each cell's rest is the next one's: without this, a pot that moved a plate
// by a volt is a volt's step into what follows, a click out of silence.
void CircuitChain::settle(bool restart, std::uint32_t passes) noexcept {
    for (std::uint32_t pass = 1;; ++pass) {
        double rest = 0.0;
        for (std::uint32_t n = 0; n <= count_; ++n) {
            cell_[n].set_rest_input(rest);
            if (restart) cell_[n].reset();
            if (n < count_) driven_ = cell_[n].rest_voltage(out_[n]);
            rest = cell_[n].rest_voltage(out_[n]);
        }
        if (pass == passes) break;
        bool moved = false;
        for (std::uint32_t n = count_; n-- > 0;)
            moved = cell_[n].set_rest_load(cell_[n + 1].rest_line()) || moved;
        if (!moved) break;
    }
    for (std::uint32_t n = 0; n < count_; ++n) cell_[n].set_load(cell_[n + 1].rest_line());
    quiet_ = true;
}

void CircuitChain::reset() noexcept { settle(true, kPassesRt); }

void CircuitChain::set_controls(const double* controls) noexcept {
    for (std::uint32_t n = 0; n <= count_; ++n) cell_[n].set_controls(controls);
    if (quiet_) settle(false, kPassesRt);
}

void CircuitChain::load(double feedback) noexcept {
    for (std::uint32_t n = count_; n > 0; --n) cell_[n - 1].set_load(cell_[n].input_line(n == count_ ? feedback : 0.0));
}

double CircuitChain::solve(double input) noexcept {
    double out[kMaxOutputs] = {};
    for (std::uint32_t n = 0; n < count_; ++n) {
        cell_[n].solve(input, 0.0, out);
        input = out[0];
    }
    return input;
}

bool CircuitChain::bent(double driven, double feedback) noexcept {
    if (count_ == 0) return false;
    for (std::uint32_t n = 0; n + 1 < count_; ++n)
        if (cell_[n].load_error(cell_[n + 1]) > kBentV) return true;
    if (std::fabs(driven - driven_) <= kDrivenV) return false;
    if (cell_[count_ - 1].load_error_ahead(cell_[count_], driven, feedback) <= kBentV) return false;
    double out[kMaxOutputs] = {};
    cell_[count_].solve(driven, feedback, out);
    return cell_[count_ - 1].load_error(cell_[count_]) > kBentV;
}

double CircuitChain::play(double input, double feedback) noexcept {
    quiet_ = quiet_ && input == 0.0 && feedback == 0.0;
    if (!quiet_) load(feedback);
    double driven = solve(input);
    if (!quiet_ && bent(driven, feedback)) {
        load(feedback);
        driven = solve(input);
    }
    for (std::uint32_t n = 0; n < count_; ++n) cell_[n].commit();
    driven_ = driven;
    return driven;
}

std::uint64_t CircuitChain::restarts() const noexcept {
    std::uint64_t n = 0;
    for (std::uint32_t c = 0; c <= count_; ++c) n += cell_[c].restarts();
    return n;
}

void CircuitChain::copy_state(const CircuitChain& from) noexcept {
    for (std::uint32_t n = 0; n <= count_; ++n) cell_[n].copy_state(from.cell_[n]);
    quiet_ = from.quiet_;
    driven_ = from.driven_;
}

}  // namespace sonora::dsp

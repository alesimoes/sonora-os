// SPDX-License-Identifier: GPL-3.0-or-later
//
// CircuitCells one after another as one circuit (ADR-0417 section 2): each
// cell's output 0 drives the next one's kInput and is loaded by it, by the
// next cell's own network and valve and not by a copy of the parts.
//
// A sample goes through twice. From the end to the start, each cell says what
// it will draw from the plate before it (LoadLine); then, from the start, each
// is solved on that load. Where a valve bent too much for its line both are
// done once more, never oftener. The last cell is the caller's to solve, for a
// loop may be closed round it.
#pragma once

#include <array>
#include <cstdint>

#include "sonora/dsp/circuit_cell.h"
#include "sonora/rt.h"

namespace sonora::dsp {

class CircuitChain {
public:
    static constexpr std::uint32_t kMaxCells = 9;  // the last one counted

    // Not real-time; as CircuitCell::prepare(). `cells` before `last`.
    bool prepare(const CircuitSpec* cell, std::uint32_t cells, const CircuitSpec& last, double sample_rate,
                 const double* controls, std::uint32_t control_count, const char** error,
                 ValveTables* tables = nullptr);
    void reset() noexcept SONORA_RT;
    // As CircuitCell::set_controls(). At rest every cell goes to its new
    // operating point, those after a moved plate too.
    void set_controls(const double* controls) noexcept SONORA_RT;
    // Nothing but silence since prepare() or reset().
    bool at_rest() const noexcept SONORA_RT { return quiet_; }

    // One sample through every cell but the last; what then drives that one.
    // `feedback`: where the last cell's is expected.
    double play(double input, double feedback) noexcept SONORA_RT;
    CircuitCell& last() noexcept SONORA_RT { return cell_[count_]; }

    const CircuitCell& cell(std::uint32_t n) const noexcept { return cell_[n]; }
    std::uint32_t cells() const noexcept { return count_ + 1; }
    std::uint64_t restarts() const noexcept;
    // Both prepared from the same specs.
    void copy_state(const CircuitChain& from) noexcept SONORA_RT;

private:
    void settle(bool restart, std::uint32_t passes) noexcept SONORA_RT;
    // Each cell's load, from the last to the first.
    void load(double feedback) noexcept SONORA_RT;
    // All but the last; nothing committed. What drives the last.
    double solve(double input) noexcept SONORA_RT;
    // Does a cell draw something else than its line said?
    bool bent(double driven, double feedback) noexcept SONORA_RT;

    std::array<CircuitCell, kMaxCells> cell_;
    Node out_[kMaxCells] = {};
    std::uint32_t count_ = 0;  // before the last
    double driven_ = 0.0;      // what drove the last at the sample before
    bool quiet_ = true;
};

}  // namespace sonora::dsp

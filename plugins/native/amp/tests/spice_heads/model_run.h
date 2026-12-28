// SPDX-License-Identifier: GPL-3.0-or-later
//
// The model's side of the references: the cells as CircuitCell plays them.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "bench.h"
#include "sonora/dsp/circuit_cell.h"

namespace sonora::native::suites::amp_heads {

constexpr double kEcoRate = 96000.0, kRate = 192000.0;  // 2x and 4x of 48 kHz

using Controls = decltype(amp::HeadKnobs{}.pos);

// Cells 0 to `last` (the inverter being cells) in a row, the feedback at 0 V,
// each biased from the one before it, as the engine builds them.
class Cascade {
public:
    bool prepare(const amp::HeadSpec& h, std::uint32_t last, double fs, const Controls& controls,
                 std::string& error);
    // One sample into cell 0; the last cell's outputs.
    void step(double in, double* out) noexcept;
    const dsp::CircuitCell& cell(std::size_t i) const { return cell_[i]; }

private:
    std::vector<dsp::CircuitCell> cell_;
};

// One cell alone, biased at `input_v`, its source moving round that voltage.
// Level in dB of each output at each of kAcHz: output 0's points, then 1's.
Numbers small_signal_levels(const std::function<void(double, double*)>& step, double fs, double rest_in,
                            double amplitude, std::size_t outputs);

}  // namespace sonora::native::suites::amp_heads

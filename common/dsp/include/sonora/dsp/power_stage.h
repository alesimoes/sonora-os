// SPDX-License-Identifier: GPL-3.0-or-later
//
// A push-pull output stage as a circuit (ADR-0417 section 3): from the two
// plates of the phase inverter to the loudspeaker's terminals.
//
//   plate A --Cc--+--Rstop-- grid A   tubes_per_side valves   |
//               Rleak (bias)                                    +-- output transformer --> load
//   plate B --Cc--+--Rstop-- grid B   tubes_per_side valves   |
//
// - Valves: Koren's pentode law (pentode.h), with grid current, so a hot
//   drive charges Cc and shifts the bias. Screens through their resistors.
// - Bias: fixed, or a shared cathode resistor and capacitor that move with it.
// - Supply: a reservoir behind the rectifier's and winding's resistance. Both
//   plates and screens hang on it: that is the sag.
// - Transformer: primary inductance with the Jiles-Atherton core of
//   transformer.h, winding resistance, leakage inductance, winding capacitance.
// - Load: a loudspeaker's impedance, not a resistor: its voice coil's R and L
//   and the resonance of cone and box. A stage with little feedback follows
//   that impedance, which is most of what a power amplifier's "feel" is.
//
// Two channels are two amplifiers: nothing is shared between them.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/dsp/circuit.h"
#include "sonora/dsp/pentode.h"
#include "sonora/dsp/transformer.h"
#include "sonora/rt.h"

namespace sonora::dsp {

struct SpeakerLoad {
    Value nominal_ohms, r_coil, l_coil;  // ohms, ohms, henries
    Value resonance_hz;                  // in its box
    Value q_mechanical, q_electrical;    // at that resonance
    // In series with the coil: a second inductance with a resistance across it.
    // Eddy currents in the pole piece make a coil's impedance climb slower than
    // an inductor's. Both 0: none.
    Value l_eddy, r_eddy;
};

struct OutputTransformerSpec {
    Value plate_to_plate_ohms;                 // with nominal_ohms on the secondary
    Value primary_h, leakage_h, winding_ohms;  // referred to the whole primary
    // Winding capacitance, as one capacitor across the whole primary. It is what
    // stops a cut-off's kick; 0, an ideal winding, lets it grow with the rate.
    Value winding_f;
    CoreParams core;
    Origin core_origin = Origin::Assumed;
};

struct RailSpec {
    Value idle_v, screen_idle_v;
    Value source_ohms;  // rectifier and winding, seen by the reservoir
    Value reservoir_f;
};

struct PowerStageSpec {
    PentodeDevice device;
    Origin device_origin = Origin::Assumed;  // fitted to a published curve, or nominal
    std::uint32_t tubes_per_side = 1;
    Value coupling_f, grid_leak_ohms, grid_stop_ohms, screen_ohms, grid_current_ohms;
    Value bias_v;                   // fixed bias, negative; 0 with a cathode resistor
    Value cathode_ohms, cathode_f;  // shared by every valve; 0: none
    OutputTransformerSpec transformer;
    SpeakerLoad load;
    RailSpec rail;
    // The feedback tap's voltage as a share of the load's: 0.5 for a 4 ohm
    // tap where the load hangs on 16.
    Value feedback_tap;
};

// The inverter's plates as the stage sees them within one sample: `plate` when
// the feedback tap is at `at` volts, moving `slope` volts per volt of it up to
// `reach` volts either side. A stage out of its loop has no slope.
struct InverterDrive {
    double plate[2] = {};
    double slope[2] = {};
    double at = 0.0, reach = 0.0;
    bool again = false;  // this sample was just solved for a drive near this one
};

class PowerStage {
public:
    static constexpr std::uint32_t kMaxIterations = 16;

    PowerStage();
    ~PowerStage();
    PowerStage(PowerStage&&) noexcept;
    PowerStage& operator=(PowerStage&&) noexcept;

    // Not real-time. The inverter's plates at rest, volts.
    bool prepare(const PowerStageSpec& spec, double sample_rate, double rest_a, double rest_b, const char** error);
    void reset() noexcept SONORA_RT;
    // The rail's source resistance as a multiple of the spec's. 0: stiff.
    void set_sag(double multiple) noexcept SONORA_RT;

    // As CircuitCell: solve() changes no state. Returns the voltage on the load.
    double solve(double plate_a, double plate_b) noexcept SONORA_RT;
    // The same with the loop closed: the load's voltage, whose share `tap`
    // goes back to an inverter as straight as `drive` says.
    double solve(const InverterDrive& drive, double tap) noexcept SONORA_RT;
    void commit() noexcept SONORA_RT;
    double slope_a() const noexcept SONORA_RT;  // d(out) / d(plate) at the last solve()
    double slope_b() const noexcept SONORA_RT;

    double rail_voltage() const noexcept;
    double rest_current_per_tube() const noexcept;
    std::uint32_t max_iterations_seen() const noexcept;
    std::uint64_t restarts() const noexcept;
    void copy_state(const PowerStage& from) noexcept SONORA_RT;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace sonora::dsp

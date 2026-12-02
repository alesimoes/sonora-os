// SPDX-License-Identifier: GPL-3.0-or-later
//
// The side chain of the owner's AS-2A (rev 2.2 drawing; ADR-0356, research
// brain/research/as-2a-owner-circuit.md sections 1, 3 and 5): from the
// Peak Reduction pot to the electroluminescent panel and the photocell.
// Modelled from the drawn parts; never fitted to any other product.
//
//   node A --pot 100k (wiper, 470p to gnd)--4.7k--> paralleled double triode
//     (grids joined by 2k, plates joined, 220k to 180 V through 10k + 47u,
//      unbypassed 1k cathode)
//   --.022 (or .001, HP 150 Hz)--1M to gnd--4.7k--> pentode driver
//     (plate 10k to 220 V, screen 220k from 220 V with a 22k + 47u bypass, cathode 330R || 330u)
//   --.022--> electroluminescent panel --> photocell (OptoCell, opto.h).
//
// What each block is, and the readings made (the owner list in the research
// note holds the doubts):
// - Source: node A, as the audio path gives it (the pot's two ends both go
//   to ground in the drawing, so its source is not drawn). As_Source below
//   changes it; the audio path's tap is taken as buffered, as opto.h does.
// - The pot's law is opto.h's peak_reduction_share(): an audio taper, 0 at
//   the end of its travel. The wiper's source resistance is
//   100k x share x (1 - share), with the 470 pF: a first-order low-pass.
// - The triode pair is tabulated once in prepare() (Koren's law through
//   triode.h; grid current by its Rgi; the 1k cathode and the 220k + 10k
//   plate solved statically), because its only memory is the pole above:
//   nothing in it is reactive at audio rates (the cathode is unbypassed).
//   The long-tailed-pair reading is the alternate wiring: As2aPairWiring.
// - Coupling: .022 into the 1M grid leak, or, with the HP 150 Hz switch
//   on, .001 into it. The switch is read as selecting the smaller coupling
//   capacitor, because 1 / (2 pi 1M .001u) = 159 Hz, the label. The
//   amplifier's output resistance (about 82 k) is in series, so the corner
//   the model has is hp_corner_hz(): 147 Hz, and 6.7 Hz without the switch.
//   (The research note's other reading, .001 with 4.7k, would put the
//   corner at 34 kHz and is not what the switch's label says.)
// - The pentode is the owner's 6P1P-EV = EL90 = 6AQ5 (2026-12-02), a
//   beam power pentode: Koren's pentode form (N. Koren, "Improved vacuum
//   tube models for SPICE simulations", Glass Audio 1996) with a set fitted
//   to the published nominal point (k6aq5). Network as drawn: 10k plate
//   load, screen fed by 220k with a 22k + 47u bypass, 330R || 330u cathode.
//   Calculated rest: plate 151 V, screen 58 V, cathode 2.5 V, Ik 7.6 mA,
//   gain about -24. The screen's sag (220k x 47u, 22k series) and the
//   cathode's bias
//   (330R x 330u) are the two slow states; the grid conducts above +0.3 V,
//   charging the coupling capacitor (the real circuit's blocking).
// - The EL panel and the cell are opto.h's, unchanged: B = B0 exp(-b/sqrt(V))
//   on the plate swing (the .022 into the panel is a high-pass of 7.2 Hz
//   here, the panel's leakage not being published), then two-stage carrier
//   kinetics. Their published behaviour (50 % release in about 0.06 s,
//   0.5 to 5 s complete, very fast attack, program dependent) is held by
//   the suite through this whole chain.
//
// Real time: prepare() allocates (the table); every other call is bounded
// arithmetic, noexcept SONORA_RT, no exceptions, no I/O. The side chain
// runs at the base rate: the cell is slow, and the audio path's
// oversampling stays out of it.
#pragma once

#include <vector>

#include "sonora/dsp/as2a_link.h"
#include "sonora/dsp/opto.h"
#include "sonora/rt.h"

namespace sonora::dsp {

// How the double triode's two sections are wired (research 5.2).
enum class As2aPairWiring {
    Joined,        // as the drawing reads: grids and plates joined, one 1k cathode
    LongTailed,    // the owner's reading: grid 2 grounded, output at plate 1
};

// Where the side chain takes its signal.
enum class As2aSource {
    NodeA,  // the junction of the 68k and the 10k / Limit (default)
    NodeB,  // after the 10k (the photocell's node): follows the Limit switch
};

// The one constant that picks the wiring.
constexpr As2aPairWiring kAs2aDefaultWiring = As2aPairWiring::Joined;

struct As2aSideChainConfig {
    As2aPairWiring wiring = kAs2aDefaultWiring;
    As2aSource source = As2aSource::NodeA;
    // The photocell's parallel resistor, ohms; 0 = none (the cell alone).
    double parallel_ohms = 0.0;
    OptoCellParams cell{};
};

// What the last sample did at each stage, volts (tests and the faceplate).
struct As2aSideChainProbe {
    double wiper = 0.0;       // after the pot and the 470p low-pass
    double triode_plate = 0.0;  // AC plate voltage of the pair
    double pentode_grid = 0.0;  // after the coupling and the HP switch
    double pentode_plate = 0.0; // absolute plate voltage
    double screen = 0.0;
    double cathode = 0.0;
    double el_volts = 0.0;    // across the panel
};

class As2aSideChain {
public:
    void prepare(double sample_rate, int max_block, const As2aSideChainConfig& cfg = {});
    void reset() noexcept SONORA_RT;

    // Controls; safe at any time. The pot is smoothed (two 10 ms poles) so a moved
    // knob does not step the amplifier; the switches act at once (nothing
    // in the audio path hears them, only the cell does).
    void set_peak_reduction(float position_0_to_1) noexcept SONORA_RT;
    void set_hp_150(bool on) noexcept SONORA_RT;
    // The pot lands on its target at once, for a value that is the initial
    // state, not automation (what reset() does to it, without the signal).
    void snap_controls() noexcept SONORA_RT;
    // true = COMPRESS (10k bypassed), false = LIMIT; changes the meter's
    // reading and, for As2aSource::NodeB, the tap.
    void set_limit_closed(bool closed) noexcept SONORA_RT;

    // n samples of node A volts in; the cell's resistance after each (the
    // audio path uses sample i's value on sample i + 1: the loop's one
    // delay). gr_db_out (gain reduction at the audio path's output for the
    // nominal 68k / 10k divider, dB, 0 when dark) and lamp_out (the panel's
    // brightness, 0..1, smoothed 10 ms) may be null. Non-finite input is
    // taken as 0.
    void process(const float* node_a_volts, float* shunt_ohms, int n, float* gr_db_out,
                 float* lamp_out) noexcept SONORA_RT;

    // The analytic corner of the coupling's high-pass, Hz, for the switch
    // position, with the amplifier's output resistance in series.
    double hp_corner_hz(bool hp_150) const noexcept;
    const As2aSideChainProbe& probe() const noexcept { return probe_; }
    const OptoCell& cell() const noexcept { return cell_; }
    double sample_rate() const noexcept { return fs_; }

    // The nominal divider, for the meter and for tests' stand-in audio path:
    // 68k series, 68k shunt at node A, the 10k in series (limit) or bypassed
    // (compress), the cell from node B to ground. Gains from the input
    // voltage to node A and to node B; the reduction in dB is node B's
    // against a dark cell's.
    static double node_a_per_input(double cell_ohms, bool limit_closed) noexcept SONORA_RT;
    static double node_b_per_input(double cell_ohms, bool limit_closed) noexcept SONORA_RT;
    static double divider_gain_db(double cell_ohms, double dark_ohms, bool limit_closed) noexcept SONORA_RT;

private:
    void update_pot() noexcept SONORA_RT;
    void update_wiper() noexcept SONORA_RT;
    void update_coupling() noexcept SONORA_RT;
    double tabulate(double v) const noexcept SONORA_RT;

    double fs_ = 48000.0, dt_ = 1.0 / 48000.0;
    As2aSideChainConfig cfg_;
    OptoCell cell_;
    std::vector<double> table_;
    double table_step_inv_ = 0.0, table_min_ = 0.0;
    // Controls.
    float pos_target_ = 0.0f;
    double pos_ = 0.0, pos_mid_ = 0.0, pos_coeff_ = 0.0, share_ = 0.0;
    bool hp_150_ = false, limit_closed_ = true;
    // The first-order sections, bilinear (the corners are far below the
    // Nyquist at every rate): input pole, coupling, panel's DC block.
    double lp_a_ = 0.0, lp_b_ = 0.0, lp_x1_ = 0.0, lp_y1_ = 0.0;
    double hp_a_ = 0.0, hp_b_ = 0.0, hp_x1_ = 0.0, hp_y1_ = 0.0;
    double dc_a_ = 0.0, dc_b_ = 0.0, dc_x1_ = 0.0, dc_y1_ = 0.0;
    // The pentode's slow states and its plate.
    double vg2_ = 0.0, vk_ = 0.0, vp_ = 0.0;
    double vc2_ = 0.0;  // the screen bypass capacitor's voltage
    double vg2_0_ = 0.0, vk_0_ = 0.0, vp_0_ = 0.0;
    double lamp_ = 0.0, lamp_coeff_ = 0.0, lamp_full_ = 1.0, dark_ohms_ = 5.0e6;
    As2aSideChainProbe probe_;
};

}  // namespace sonora::dsp

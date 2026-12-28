// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a cabinet is to the amplifier that drives it (ADR-0417 section 9): the
// impedance of its speaker in its box, for dsp::PowerStage.
//
//   Z(s) = R + s L1 + (s L2 || R2) + R (Qm / Qe) * (s w0 / Qm) / (s^2 + s w0 / Qm + w0^2)
//
// - The peak: the speaker's resonance and Qs moved by the box, by the same
//   box_stiffening() the response uses. Closed: w0, Qm and Qe are that many
//   times the free-air ones, and BoxModel::leak_q is in parallel with Qm. Open:
//   as in free air, an assumption.
// - The rise: a coil in iron is not an inductor. Its impedance climbs slower
//   than f, so the coil is L1 and a second inductance with a resistance across
//   it, fitted to the maker's impedance curve.
// - The level: the amplifier's tap is taken as set for the cabinet, so the
//   curve is scaled from the speaker's nominal ohms (cabinets::kSpeakers) to
//   the head's. Speakers wired in series and parallel keep one's curve. A
//   wrong tap is not modelled.
//
// No double counting with cab_model.h: the response there is the pressure for a
// given voltage at the terminals, whatever drives them. How far that voltage
// follows this impedance is the power stage's output resistance and feedback.
// So neither the damping nor the peak may be added to the response as well.
#pragma once

#include <cstdint>

#include "cab_model.h"
#include "sonora/dsp/power_stage.h"  // SpeakerLoad

namespace sonora::native::cab {

struct ImpedancePoint {
    double hz = 0.0, ohms = 0.0;  // hz 0 ends the list
    dsp::Origin origin = dsp::Origin::Assumed;
};
constexpr std::uint32_t kMaxImpedancePoints = 8;

// One speaker's coil, at its own nominal ohms, in free air. Qm and Qe follow
// from SpeakerModel::q_total: Qm = Qt peak / dc, Qe = Qt / (1 - dc / peak).
struct CoilModel {
    dsp::Value dc_ohms, peak_ohms;
    dsp::Value l1_h, l2_h, r2_ohms;
    // Read from the maker's curve, for the fit's test; none when there is no curve.
    ImpedancePoint published[kMaxImpedancePoints];
};

// speaker_coils.cpp. 1 to cabinets::kSpeakerCount; zeros for any other.
CoilModel coil(std::uint32_t speaker) noexcept;

// How many times the free-air resonance the cone has in this box:
// sqrt(1 + Vas / Vb) closed, 1 open. cab_model.cpp takes it from here.
double box_stiffening(const SpeakerModel& speaker, const BoxModel& box, cabinets::Back back) noexcept;

// A catalogue cabinet and speaker (cabinets::Rig: neither is 0) as the load of
// an amplifier whose tap is nominal_ohms. False, *out untouched, for a cabinet
// that is no shape or a part that is not written. Each value carries the worst
// origin of what it is made of. Not real-time.
bool speaker_load(std::uint32_t cabinet, std::uint32_t speaker, dsp::Value nominal_ohms, dsp::SpeakerLoad* out) noexcept;

// |Z| of a load, for the tests and the reports.
double load_ohms(const dsp::SpeakerLoad& load, double hz) noexcept;

}  // namespace sonora::native::cab
